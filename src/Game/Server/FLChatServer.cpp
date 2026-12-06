// The server's chat router: decodes a chat message from a client, runs slash commands and
// group-control messages, prefixes the sender's name, and routes the text to a private, universe,
// system, local or group target.
//
// Reached from exactly one place: IServerImpl::SubmitChat (the IChatServer slot), defined at the
// bottom of this file, which forwards to Server_SubmitChat. Every FDUMP notice carries the
// retail source file name as its __FILE__.
//
// Retail: Server.dll, Server\FLChatServer.cpp.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Server/PlayerData.h"
#include "Server/StarSystem.h"
#include "RPC/IClient.h"
#include "ServerInternal.h"
#include <windows.h>
#include <cstring>
#include <cwchar>
#include <list>
#include <new>
#include <regex>
#include <set>
#include <string>
#include <vector>
#include "Server/IServerImpl.h"   // IServerImpl, Server
#include "Space/SrvGameObject.h"
#include "Server/GroupChat.h"
#include "GF/BaseDB.h"
#include "Common/RenderDisplayList.h"
#include <cstdarg>
#include <cstdlib>

// What SubmitChat does, in retail order:
//   1. builds the slash-command table once (flag DAT_06d8f610);
//   2. group-control messages (Target == 0x00010004) go straight to the
//      invite / leave / join verbs and nothing else happens;
//   3. decodes the BinaryRDL text; a leading '/' is matched against the command
//      table, and a matched command either swallows the message or rewrites the
//      target/payload and lets it continue;
//   4. prefixes "<sender name>: " as rich text, appends the original payload (or
//      a red "<message too big>"), re-encodes;
//   5. routes on the target CHAT_ID: private, universe, system, local, group.
// FUN_06d19180: a CHAT_ID from a player/session id, bytes 2 and 3 zero (CHAT_ID{word}).
// FUN_06d19ef0 is the same with word 0.
unsigned int MakeChatID(unsigned int id) { return id & 0xffff; }

// The exported hook slots g_pPrivateChatHook / g_pSystemChatHook /
// g_pUniverseChatHook are declared in Pub.h and defined further down this
// file.

// Constants local to this file.
namespace
{
    // ---------------------------------------------------------------------------
    // Chat ids. Each is a CHAT_ID global set by its own CRT initializer, which
    // writes the word and byte 2 and leaves byte 3 at its .data zero:
    //   LAB_06d18930  DAT_06d8f5f0  word 0, byte2 0   console / "nobody"
    //   LAB_06d18940  DAT_06d8f5ec  word 0, byte2 1   universe
    //   LAB_06d18960  DAT_06d8f5e8  word 1, byte2 1   system
    //   LAB_06d18980  DAT_06d8f5e4  word 2, byte2 1   local
    //   LAB_06d189a0  DAT_06d8f5e0  word 3, byte2 1   group
    //   LAB_06d189c0  DAT_06d8f5dc  word 4, byte2 1   group control
    // Byte 2 is the "channel" flag: a CHAT_ID whose byte 2 is zero names a player.
    // Every comparison in SubmitChat is a full-dword CMP against these.
    // ---------------------------------------------------------------------------
    const unsigned int CHAT_ID_CONSOLE  = 0x00000000;
    const unsigned int CHAT_ID_UNIVERSE = 0x00010000;
    const unsigned int CHAT_ID_SYSTEM   = 0x00010001;
    const unsigned int CHAT_ID_LOCAL    = 0x00010002;
    const unsigned int CHAT_ID_GROUP    = 0x00010003;
} // namespace
// PlayerGroup.cpp's CPlayerGroup senders use the same global, hence extern.
extern const unsigned int GROUP_CHAT_SOURCE_ID = 0x00010004;

// FUN_06d19110 (cdecl): the control block to every active slot, through the IChatClient
// with no null test. The ushort param is read once, before the loop.
void Server_BroadcastGroupControl(unsigned int msgType, unsigned int param) {
    PlayerData* slot = g_Players.TraverseActive(nullptr);
    if (slot == nullptr)
        return;
    unsigned int const word = param & 0xffff;
    do {
        unsigned int const target = MakeChatID(slot->GetClientID());
        GroupMsgPayload payload;
        payload.msgType = msgType;
        payload.param = word;
        g_ChatClientInterface->SendCommonChatMsg(ChatID(target), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
        slot = g_Players.TraverseActive(slot);
    } while (slot != nullptr);
}

// Helpers local to this file.
namespace
{
    // ---------------------------------------------------------------------------
    // Buffers and codec objects.
    // ---------------------------------------------------------------------------
    wchar_t g_ChatText[0x400];        // .data:06d8e9b0, decoded text (0x400 wchar)
    char g_ChatSendBuffer[0x400];     // .data:06d8e5a8, the encoded outgoing message
    char g_ChatCommandBuffer[0x400];  // .data:06d8f1b8, echo / channel re-encodes

    // Retail keeps the reader (.data:06d8f1b0) and the first writer (.data:06d8e9a8) as
    // function-local statics of SubmitChat (guard DAT_06d8f1b4); the second writer
    // (.data:06d8f5b8, CRT initializer LAB_06d18e90) is used only by the command handlers.
    // All three are plain file-scope objects here; their constructors only store the vptr.
    CBinaryRDLReader g_ChatReader;
    CBinaryRDLWriter g_ChatWriter;
    CBinaryRDLWriter g_ChatCommandWriter;

    const char* const g_ChatServerFile = "E:\\FL\\Scratch\\Source\\Server\\FLChatServer.cpp";

    // Every notice in this file has this shape, unconditionally.
    void ChatNotice(int line, const char* message)
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_ChatServerFile, line, message);
    }
} // namespace

// ---------------------------------------------------------------------------
// The group verbs. Every reply goes to the client as an 8-byte control block
// on the group-control channel: IChatClient::SendCommonChatMsg(recipient, 0x00010004, 8,
// &{Type, Param}).
// ---------------------------------------------------------------------------
struct ChatGroupControl {
    unsigned int type;    // +0x00
    unsigned int param;   // +0x04, a ushort zero-extended
};

// Helpers local to this file.
namespace
{
    void ChatGroup_Send(unsigned int recipient, unsigned int type, unsigned int param)
    {
        ChatGroupControl payload;
        payload.type = type;
        payload.param = param & 0xffff;
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(recipient)),
                                                  ChatID(GROUP_CHAT_SOURCE_ID), sizeof(payload), &payload);
    }

    // FUN_06d19f20 (cdecl): Inviter asks Invitee into his group. Name, when given, must match
    // the invitee's character name (_wcsicmp).
    void ChatGroup_Invite(unsigned int inviter, unsigned int invitee, const wchar_t* name)
    {
        // The inviter's slot is indexed unchecked.
        PlayerData& inviterSlot = g_Players[inviter];

        if (!g_Players.IsValid(invitee))
            return;
        PlayerData& inviteeSlot = g_Players[invitee];
        if (!inviteeSlot.HasSelectedCharacter())
            return;
        if (name != nullptr &&
            _wcsicmp(name, inviteeSlot.GetCharacterName()) != 0)
            return;

        // A groupless inviter founds one, joining it first.
        CPlayerGroup* group = inviterSlot.GetGroup();
        if (group == nullptr) {
            group = new CPlayerGroup();                            // operator new(0x30)
            group->AddMember(inviter);
        }

        if (inviterSlot.GetClientID() == inviteeSlot.GetClientID()) {
            ChatGroup_Send(inviter, BaseGroupMessage::CANNOT_INVITE_SELF, inviterSlot.GetClientID());  // inviting yourself
            return;
        }
        if (inviteeSlot.GetGroupMissionID() != 0) {
            ChatGroup_Send(inviterSlot.GetClientID(), BaseGroupMessage::JOIN_FAILED_MISSION, inviteeSlot.GetClientID());
            return;
        }
        if (group->GetMemberCount() >= 8) {
            ChatGroup_Send(inviter, BaseGroupMessage::GROUP_FULL, inviterSlot.GetClientID());  // group full
            return;
        }
        if (group->IsMember(inviteeSlot.GetClientID())) {
            ChatGroup_Send(inviter, BaseGroupMessage::ALREADY_IN_YOUR_GROUP, inviteeSlot.GetClientID());  // already a member
            return;
        }
        // Retail re-reads the inviter's m_Group here rather than reusing the local.
        inviterSlot.GetGroup()->AddInvite(inviteeSlot.GetClientID());
        ChatGroup_Send(inviter, BaseGroupMessage::INVITE_SENT, inviteeSlot.GetClientID());
        ChatGroup_Send(inviteeSlot.GetClientID(), BaseGroupMessage::INVITE_RECEIVED, inviter);
    }

    // FUN_06d1a2e0 (cdecl): Joiner accepts Inviter's invitation.
    void ChatGroup_Join(unsigned int joiner, unsigned int inviter, const wchar_t* name)
    {
        PlayerData& joinerSlot = g_Players[joiner];                  // unchecked

        if (!g_Players.IsValid(inviter))
            return;
        PlayerData& inviterSlot = g_Players[inviter];
        if (!inviterSlot.HasSelectedCharacter())
            return;
        if (name != nullptr &&
            _wcsicmp(name, inviterSlot.GetCharacterName()) != 0)
            return;

        CPlayerGroup* const oldGroup = joinerSlot.GetGroup();
        CPlayerGroup* const group = inviterSlot.GetGroup();

        if (joinerSlot.GetClientID() == inviterSlot.GetClientID()) {
            ChatGroup_Send(joiner, BaseGroupMessage::CANNOT_JOIN_OWN_GROUP, joinerSlot.GetClientID());
            return;
        }
        if (group == nullptr || !group->IsInvited(joinerSlot.GetClientID())) {
            ChatGroup_Send(joiner, BaseGroupMessage::NOT_INVITED, joinerSlot.GetClientID());
            return;
        }
        if (group->IsMember(joinerSlot.GetClientID())) {
            ChatGroup_Send(joiner, BaseGroupMessage::ALREADY_MEMBER, inviterSlot.GetClientID());
            return;
        }
        if (joinerSlot.GetGroupMissionID() != 0) {
            ChatGroup_Send(joinerSlot.GetClientID(), BaseGroupMessage::JOIN_FAILED_MISSION, joinerSlot.GetClientID());
            return;
        }
        if (group->GetMemberCount() >= 8) {
            ChatGroup_Send(joiner, BaseGroupMessage::GROUP_NOW_FULL, inviterSlot.GetClientID());
            return;
        }
        if (oldGroup != nullptr)
            oldGroup->DelMember(joinerSlot.GetClientID());
        ChatGroup_Send(joinerSlot.GetClientID(), BaseGroupMessage::JOINED_GROUP, inviterSlot.GetClientID());
        group->AddMember(joinerSlot.GetClientID());
        group->DelInvite(joinerSlot.GetClientID());
    }

    // FUN_06d1a6b0 (cdecl): Player leaves his group; a groupless player is told so with type
    // 0x12.
    void ChatGroup_Leave(unsigned int player)
    {
        PlayerData& slot = g_Players[player];                        // unchecked
        CPlayerGroup* const group = slot.GetGroup();
        if (group != nullptr) {
            group->DelMember(slot.GetClientID());
            return;
        }
        ChatGroup_Send(slot.GetClientID(), BaseGroupMessage::NOT_IN_GROUP, slot.GetClientID());
    }
} // namespace

// ---------------------------------------------------------------------------
// The slash-command table.
// ---------------------------------------------------------------------------

// SubmitChat's on-stack context, handed to every command callback.
struct ChatCommandContext {
    ChatID sender;         // +0x00
    ChatID target;         // +0x04
    const char* data;       // +0x08 the encoded message (RenderDisplayList bytes)
    unsigned long size;     // +0x0C
    bool passThrough;      // +0x10  set: continue with the rewritten message
};

// Callbacks are cdecl and return a bool the matcher ignores.
typedef bool (__cdecl* ChatCommandFn)(ChatCommandContext* ctx, std::vector<std::wstring>* args);

// Server.dll's own RDL append (FUN_06d1b1b0). Retail clones the node, inserts it at the
// tail (the insert clones AGAIN, FUN_06d1b4a0) and deletes the first clone; the net effect
// is one clone at the tail, which this does with a single Clone. No null or allocation
// tests, as in retail. Common.dll keeps its own copy, as retail does. Shared with
// PlayerData::ReportCheat (PlayerDB.cpp).
void Server_RdlAppend(RenderDisplayList& rdl, const CRDLNode& node) {
    CRDLNode* copy = node.Clone();
    RdlListNode* sentinel = rdl.GetNodeList();
    RdlListNode* tail = sentinel->prev;
    RdlListNode* entry = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
    entry->next = sentinel;
    entry->prev = tail;
    entry->node = copy;
    sentinel->prev = entry;
    tail->next = entry;
    rdl.IncrementCount();
}

// Helpers local to this file.
namespace
{
    // One list element, 8 bytes in retail: {rpattern*, callback}.
    //
    // DEVIATION (library substitution; docs/deviations.md, GRETA / std::wregex): retail's
    // pattern is a statically linked GRETA rpattern (ctor FUN_06d1be80, match FUN_06d1f300,
    // size 0x68) built with flags 0x8000 (C-string mode, case-sensitive, not multiline).
    // The std::wregex stand-in reproduces its semantics:
    // - `.` is spelled `[^\n]`: GRETA's dot (vtable PTR_06d6906c) fails only on NUL or '\n',
    //   while ECMAScript's also refuses '\r', U+2028 and U+2029.
    // - `^` is GRETA's beginning-of-STRING node (FUN_06d284c0); MSVC's `^` also matches after
    //   every '\n', so ChatCommand::match passes match_continuous (every pattern starts with
    //   `^`).
    // - `\s` is built by ChatCommand_SpaceClass: GRETA classifies code units <= 0xff with
    //   msvcrt _isctype on the "C" table (0x09-0x0D, 0x20; no retail module sets LC_CTYPE)
    //   and the rest with iswctype, i.e. GetStringTypeW C1_SPACE. UCRT's ctype<wchar_t> would
    //   also accept U+0085 and U+00A0, which retail rejects. None of the added characters is
    //   special inside a bracket expression.
    std::wstring ChatCommand_SpaceClass()
    {
        std::wstring classObject;
        classObject.push_back(L'[');
        classObject.push_back((wchar_t)0x09);   // 0x09 .. 0x0D
        classObject.push_back(L'-');
        classObject.push_back((wchar_t)0x0d);
        classObject.push_back((wchar_t)0x20);
        for (unsigned int code = 0x100; code <= 0xffff; ++code) {
            const wchar_t ch = (wchar_t)code;
            WORD type = 0;
            if (GetStringTypeW(CT_CTYPE1, &ch, 1, &type) != 0 && (type & C1_SPACE) != 0)
                classObject.push_back(ch);
        }
        classObject.push_back(L']');
        return classObject;
    }
} // namespace

struct ChatCommand {
    std::wregex* m_Pattern;
    ChatCommandFn m_Callback;

    // FUN_06d18be0.
    bool Match(ChatCommandContext* ctx, const wchar_t* text) const;
};

// Helpers local to this file.
namespace
{
    // .data:DAT_06d8f5bc (built by LAB_06d18a20). Its atexit FUN_06d18a60 frees the nodes but
    // never the patterns -- they are deliberately leaked here too.
    std::list<ChatCommand> g_ChatCommands;
    bool g_ChatCommandsBuilt = false;   // .data:DAT_06d8f610

    // FUN_06d18ac0 (thiscall). A failed allocation leaves Pattern null (VC6 operator new
    // returns null), hence the nothrow new.
    ChatCommand ChatCommand_Make(const wchar_t* text, ChatCommandFn callback)
    {
        ChatCommand entry;
        entry.m_Pattern = nullptr;
        entry.m_Callback = callback;
        if (text != nullptr)
            entry.m_Pattern = new (std::nothrow) std::wregex(text, std::regex_constants::ECMAScript);
        return entry;
    }
} // namespace

// FUN_06d18be0 (thiscall on the entry): true on any match, whatever the callback returns;
// the callback gets one string per backref (0 = whole match).
bool ChatCommand::Match(ChatCommandContext* ctx, const wchar_t* text) const
{
    if (m_Pattern == nullptr)
        return false;
    std::wcmatch match;
    // match_continuous = GRETA's beginning-of-string `^` (see ChatCommand).
    if (!std::regex_search(text, match, *m_Pattern, std::regex_constants::match_continuous))
        return false;
    if (m_Callback == nullptr)
        return true;
    std::vector<std::wstring> args(match.size());
    for (size_t index = 0; index < match.size(); ++index)
        args[index].assign(match[index].first, match[index].second);
    m_Callback(ctx, &args);
    return true;
}

// Server_SendStyledChat -- retail FUN_06d18ea0 (cdecl). Only caller: CPlayerGroup::SendChat.
// The vswprintf is unbounded, as in retail. Sent from the console id only when encoding
// succeeds; no null test on the interface, no notice on failure. The appends are
// FUN_06d1b1b0 inlined (Server_RdlAppend).
void __cdecl Server_SendStyledChat(unsigned short style, unsigned int target,
                                   const wchar_t* fmt, ...)
{
    wchar_t text[0x400];
    va_list args;
    va_start(args, fmt);
    _vswprintf(text, fmt, args);
    va_end(args);

    RenderDisplayList rdl;
    {
        CStyleNode node(style);
        Server_RdlAppend(rdl, node);
    }
    {
        CTextNode node(static_cast<const wchar_t*>(text), -1);
        Server_RdlAppend(rdl, node);
    }
    unsigned int size = 0;
    if (g_ChatCommandWriter.WriteBuffer(rdl, g_ChatCommandBuffer, 0x400, size)) {
        g_ChatClientInterface->SendCommonChatMsg(ChatID(target), ChatID(CHAT_ID_CONSOLE), size,
                                                  g_ChatCommandBuffer);
    }
}

// Helpers local to this file.
namespace
{
    // FUN_06d1aa70 (cdecl): rewrite the message for a channel command -- target := Channel,
    // payload := StyleNode(Style) + TextNode(Message) -- and ask SubmitChat to carry on with it.
    void ChatCommand_Redirect(ChatCommandContext* ctx, const std::wstring& message,
                              unsigned int channel, unsigned short style)
    {
        ctx->target = ChatID(channel);
        RenderDisplayList rdl;
        {
            CStyleNode node(style);
            Server_RdlAppend(rdl, node);
        }
        {
            CTextNode node(message, -1);                            // basic_string overload
            Server_RdlAppend(rdl, node);
        }
        unsigned int size = 0;
        if (g_ChatCommandWriter.WriteBuffer(rdl, g_ChatCommandBuffer, 0x400, size)) {
            ctx->data = g_ChatCommandBuffer;
            ctx->size = size;
            ctx->passThrough = true;
        } else {
            ChatNotice(0x21e, "Failed to re-encode chat message.\n");
        }
    }

    // FUN_06d1a800: "/echo <text>" -- send the text back to the sender alone, styled 0x3ea8.
    // Swallows the message.
    bool __cdecl ChatCommand_Echo(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        RenderDisplayList rdl;
        {
            CStyleNode node(0x3ea8);
            Server_RdlAppend(rdl, node);
        }
        if (args->size() == 2) {
            CTextNode node((*args)[1], -1);                         // basic_string overload
            Server_RdlAppend(rdl, node);
        } else {
            CTextNode node(L"invalid argument count", -1);
            Server_RdlAppend(rdl, node);
        }
        unsigned int size = 0;
        if (g_ChatCommandWriter.WriteBuffer(rdl, g_ChatCommandBuffer, 0x400, size)) {
            g_ChatClientInterface->SendCommonChatMsg(ctx->sender, ctx->sender, size, g_ChatCommandBuffer);
        } else {
            ChatNotice(0x1ff, "Failed to encode echo message.\n");
        }
        return true;
    }

    // LAB_06d1a1a0: "/invite <name>", "/i <name>". Only players (byte 2 of the sender clear);
    // the name is looked up among account characters.
    bool __cdecl ChatCommand_Invite(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (((ctx->sender.m_ID >> 16) & 0xff) != 0)
            return true;
        if (args->size() < 3)
            return false;
        CaseInsensitiveWString name((*args)[2].c_str());
        CAccount* const account = g_Players.FindAccountFromCharacterName(name);
        if (account != nullptr && account->GetClientID() != 0)       // CAccount+0x34
            ChatGroup_Invite(ctx->sender.GetPlayerID(), account->GetClientID(), (*args)[2].c_str());
        return true;
    }

    // LAB_06d1a570: "/join <name>", "/j <name>" -- the invite handler's twin.
    bool __cdecl ChatCommand_Join(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (((ctx->sender.m_ID >> 16) & 0xff) != 0)
            return true;
        if (args->size() < 3)
            return false;
        CaseInsensitiveWString name((*args)[2].c_str());
        CAccount* const account = g_Players.FindAccountFromCharacterName(name);
        if (account != nullptr && account->GetClientID() != 0)
            ChatGroup_Join(ctx->sender.GetPlayerID(), account->GetClientID(), (*args)[2].c_str());
        return true;
    }

    // LAB_06d1a740: "/leave", "/lv" -- FUN_06d1a6b0 inlined on the sender.
    bool __cdecl ChatCommand_Leave(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (((ctx->sender.m_ID >> 16) & 0xff) != 0)
            return true;
        if (args->size() < 2)
            return false;
        ChatGroup_Leave(ctx->sender.GetPlayerID());
        return true;
    }

    // LAB_06d1aa30 / LAB_06d1ac50 / LAB_06d1ac90 / LAB_06d1acd0: exactly three backrefs, else
    // nothing; always true.
    bool __cdecl ChatCommand_Universe(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], CHAT_ID_UNIVERSE, 0xd681);
        return true;
    }

    bool __cdecl ChatCommand_System(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], CHAT_ID_SYSTEM, 0xd801);
        return true;
    }

    bool __cdecl ChatCommand_Local(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], CHAT_ID_LOCAL, 0x1d9d);
        return true;
    }

    bool __cdecl ChatCommand_Group(ChatCommandContext* ctx, std::vector<std::wstring>* args)
    {
        if (args->size() == 3)
            ChatCommand_Redirect(ctx, (*args)[2], CHAT_ID_GROUP, 0xba28);
        return true;
    }

    // True when Data holds whole binary RDL records (the layout BinaryRDLWriter::write_buffer gives
    // every chat message): an 8-byte header {type, length}, then length bytes; a text record
    // holds a terminator within its length, a TRA, position or style record at least its 8, 9
    // or 2 bytes of fields.
    bool Server_IsWholeRdlBuffer(const void* data, unsigned long size)
    {
        const unsigned char* cursor = static_cast<const unsigned char*>(data);
        unsigned long left = size;
        while (left != 0) {
            if (left < 8)
                return false;
            int type;
            unsigned int length;
            memcpy(&type, cursor, sizeof(type));
            memcpy(&length, cursor + 4, sizeof(length));
            if (length > left - 8)
                return false;
            if (length != 0) {
                if (type == RDL_RECORD_TEXT &&
                    wmemchr(reinterpret_cast<const wchar_t*>(cursor + 8), L'\0', length / 2) == nullptr)
                    return false;
                if ((type == RDL_RECORD_TRA && length < 8) || (type == RDL_RECORD_POSITION && length < 9) ||
                    (type == RDL_RECORD_STYLE && length < 2))
                    return false;
            }
            cursor += 8 + length;
            left -= 8 + length;
        }
        return true;
    }

    // Helpers local to this file.

    // The routing steps of Server_SubmitChat (8-12), each sending g_ChatSendBuffer
    // (encodedSize bytes) and handing the decoded g_ChatText to its hook.

    // 8. Byte 2 of the target clear: a private message.
    void SendPrivateChat(ChatID sender, ChatID target, unsigned int senderWord, unsigned int encodedSize)
    {
        if (g_PrivateChatHook != nullptr) {
            if (sender.m_ID == CHAT_ID_CONSOLE)
                g_PrivateChatHook(g_ChatText, (int)(target.m_ID & 0xffff));
            else if (target.m_ID == CHAT_ID_CONSOLE)
                g_PrivateChatHook(g_ChatText, (int)senderWord);
        }
        // To the target, when it is a live player ...
        if (g_Players.IsValid(target.m_ID & 0xffff))
            g_ChatClientInterface->SendCommonChatMsg(target, sender, encodedSize, g_ChatSendBuffer);
        // ... and always back to the sender.
        g_ChatClientInterface->SendCommonChatMsg(sender, target, encodedSize, g_ChatSendBuffer);
    }

    // 9. Universe: admins and the console only.
    void SendUniverseChat(ChatID target, PlayerData* senderSlot, unsigned int senderWord, unsigned int encodedSize)
    {
        if (senderSlot != nullptr &&
            !senderSlot->GetAccount()->IsAdmin()) {   // CAccount +0x32
            ChatNotice(0x31e, "Universe chat attempted from an account without the proper rights.\n");
            return;
        }
        if (g_UniverseChatHook != nullptr)
            g_UniverseChatHook(g_ChatText, (int)senderWord);
        for (PlayerData* slot = g_Players.TraverseActive(nullptr); slot != nullptr;
             slot = g_Players.TraverseActive(slot)) {
            g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(slot->GetClientID())), target,
                                                      encodedSize, g_ChatSendBuffer);
        }
    }

    // 10. System: the sender's system and/or systemID.
    void SendSystemChat(ChatID target, PlayerData* senderSlot, int systemID, unsigned int encodedSize)
    {
        if (senderSlot == nullptr && systemID == -1) {
            ChatNotice(0x340, "System chat attempted without a player or console system.\n");
            return;
        }
        // Retail fetches the first active slot before calling the hook.
        PlayerData* slot = g_Players.TraverseActive(nullptr);
        if (g_SystemChatHook != nullptr)
            g_SystemChatHook(g_ChatText, senderSlot != nullptr
                                             ? (int)senderSlot->GetSystemID() : systemID);
        for (; slot != nullptr; slot = g_Players.TraverseActive(slot)) {
            if ((senderSlot != nullptr && slot->GetSystemID() == senderSlot->GetSystemID()) ||
                (int)slot->GetSystemID() == systemID) {
                g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(slot->GetClientID())), target,
                                                          encodedSize, g_ChatSendBuffer);
            }
        }
    }

    // 11. Local: the players whose objects the sender's own view has already created on his
    // client, then the sender himself.
    void SendLocalChat(ChatID sender, ChatID target, PlayerData* senderSlot, unsigned int senderWord,
                       unsigned int encodedSize)
    {
        if (senderSlot == nullptr) {
            ChatNotice(0x36c, "Local chat attempted from console.\n");
            return;
        }
        if (g_SystemChatHook != nullptr)
            g_SystemChatHook(g_ChatText, (int)senderSlot->GetSystemID());
        SysDB::SysMapType::iterator found = SysDB::g_SysMap.find(senderSlot->GetSystemID());   // FUN_06d15d10
        if (found != SysDB::g_SysMap.end()) {
            std::set<unsigned int> owners;                     // FUN_06d1b150
            found->second.CollectCreatedOwners(senderWord, &owners);
            std::set<unsigned int>::const_iterator it = owners.begin();
            for (; it != owners.end(); ++it) {
                g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(*it)), target,
                                                          encodedSize, g_ChatSendBuffer);
            }
        }
        g_ChatClientInterface->SendCommonChatMsg(sender, target, encodedSize, g_ChatSendBuffer);
    }

    // 12. Group.
    void SendGroupChat(PlayerData* senderSlot, unsigned int encodedSize)
    {
        if (senderSlot != nullptr && senderSlot->GetGroup() != nullptr) {
            senderSlot->GetGroup()->DeliverChat(encodedSize, g_ChatSendBuffer);
        } else {
            ChatNotice(0x37a, "Console group chat attempted. Feature is not implemented.\n");
        }
    }
} // namespace

// IServerImpl::SubmitChat (0x06d191b0).
void Server_SubmitChat(ChatID sender, unsigned long size, const void* data, ChatID target, int systemID)
{
    // 1. The command table, built once.
    if (!g_ChatCommandsBuilt) {
        // Retail .rdata strings (06d6898c .. 06d6888c):
        // u"^echo\s+(.*)", u"^(invite|i)\s+(.*)", u"^(join|j)\s+(.*)", u"^(leave|lv)",
        // u"^(universe|u)\s+(.*)", u"^(system|s)\s+(.*)", u"^(local|l)\s+(.*)",
        // u"^(group|g)\s+(.*)" -- here with `\s` = ChatCommand_SpaceClass() and
        // `.` = [^\n] (see ChatCommand).
        const std::wstring space = ChatCommand_SpaceClass();
        g_ChatCommands.push_back(ChatCommand_Make((L"^echo" + space + L"+([^\n]*)").c_str(), ChatCommand_Echo));
        g_ChatCommands.push_back(ChatCommand_Make((L"^(invite|i)" + space + L"+([^\n]*)").c_str(), ChatCommand_Invite));
        g_ChatCommands.push_back(ChatCommand_Make((L"^(join|j)" + space + L"+([^\n]*)").c_str(), ChatCommand_Join));
        g_ChatCommands.push_back(ChatCommand_Make(L"^(leave|lv)", ChatCommand_Leave));
        g_ChatCommands.push_back(ChatCommand_Make((L"^(universe|u)" + space + L"+([^\n]*)").c_str(), ChatCommand_Universe));
        g_ChatCommands.push_back(ChatCommand_Make((L"^(system|s)" + space + L"+([^\n]*)").c_str(), ChatCommand_System));
        g_ChatCommands.push_back(ChatCommand_Make((L"^(local|l)" + space + L"+([^\n]*)").c_str(), ChatCommand_Local));
        g_ChatCommands.push_back(ChatCommand_Make((L"^(group|g)" + space + L"+([^\n]*)").c_str(), ChatCommand_Group));
        g_ChatCommandsBuilt = true;
    }

    // 2. Group control: {verb, player id}.
    if (target.m_ID == GROUP_CHAT_SOURCE_ID) {
        if (size != 8)
            return;
        const unsigned int* const control = static_cast<const unsigned int*>(data);
        switch (control[0]) {
        case BaseGroupMessage::INVITE:
            ChatGroup_Invite(sender.GetPlayerID(), control[1], nullptr);
            return;
        case BaseGroupMessage::LEAVE:
            ChatGroup_Leave(sender.GetPlayerID());
            return;
        case BaseGroupMessage::JOIN:
            ChatGroup_Join(sender.GetPlayerID(), control[1], nullptr);
            return;
        default:
            return;
        }
    }

    // Retail decodes the payload and relays it to the recipients whatever its records look
    // like; the port drops a payload that is not whole records.
    if (!Server_IsWholeRdlBuffer(data, size))
        return;

    // 3. Decode.
    // RETAIL READS AN UNINITIALISED LOCAL HERE: the command pass is gated on the size
    // out-parameter, which extract_text_from_buffer (Common.dll 0x0632a8a0) never writes
    // and nothing in SubmitChat's frame writes first. Retail tests stale stack, in practice
    // non-zero. The port seeds it non-zero, so the gate reduces to `Text[0] == '/'`
    // (safety fix, docs/deviations.md "chat commands on std::wregex").
    unsigned int decodedSize = 1;
    g_ChatReader.ExtractTextFromBuffer(g_ChatText, 0x400, decodedSize,
                                         static_cast<const char*>(data), size);

    // 4. The command pass, walking the table BACKWARDS, matching the text after the '/'.
    if (decodedSize != 0 && g_ChatText[0] == L'/') {
        ChatCommandContext ctx;
        ctx.sender = sender;
        ctx.target = target;
        ctx.data = static_cast<const char*>(data);
        ctx.size = size;
        ctx.passThrough = false;
        std::list<ChatCommand>::reverse_iterator it = g_ChatCommands.rbegin();
        for (; it != g_ChatCommands.rend(); ++it) {
            if (!it->Match(&ctx, g_ChatText + 1))
                continue;
            if (!ctx.passThrough)
                return;
            sender = ctx.sender;
            target = ctx.target;
            data = ctx.data;
            size = ctx.size;
            break;
        }
    }

    // 5. "<name>: " header.
    RenderDisplayList rdl;
    const unsigned int senderWord = sender.GetPlayerID();
    PlayerData* const senderSlot = g_Players.IsValid(senderWord) ? &g_Players[senderWord] : nullptr;
    if (senderSlot != nullptr) {
        {
            CStyleNode node(0xd5ec);
            Server_RdlAppend(rdl, node);
        }
        if (senderSlot->HasSelectedCharacter()) {
            CTextNode node(senderSlot->GetCharacterName(), -1);
            Server_RdlAppend(rdl, node);
        } else {
            CTextNode node(L"<unnamed>", -1);
            Server_RdlAppend(rdl, node);
        }
    } else {
        {
            CStyleNode node(0x6c0e);
            Server_RdlAppend(rdl, node);
        }
        {
            CTextNode node(L"CONSOLE", -1);
            Server_RdlAppend(rdl, node);
        }
    }
    {
        CTextNode node(L": ", -1);
        Server_RdlAppend(rdl, node);
    }
    unsigned int encodedSize = 0;
    if (!g_ChatWriter.WriteBuffer(rdl, g_ChatSendBuffer, 0x400, encodedSize)) {
        ChatNotice(0x2d6, "Failed to encode chat sender name.\n");
        return;
    }

    // 6. Append the caller's payload after the header when it fits (32-bit sum), else a
    // red notice appended to the header list and the whole thing re-encoded.
    if (encodedSize + size <= 0x400) {
        memcpy(g_ChatSendBuffer + encodedSize, data, size);
        encodedSize = encodedSize + size;
    } else {
        // Retail assembles the attribute dword byte by byte on the stack.
        TextRenderAttributes attrs;
        attrs.packed = 0x1d1dbf11;
        {
            CTRANode node(attrs, 0xffffffff, 0);
            Server_RdlAppend(rdl, node);
        }
        {
            CTextNode node(L"<message too big>", -1);
            Server_RdlAppend(rdl, node);
        }
        if (!g_ChatWriter.WriteBuffer(rdl, g_ChatSendBuffer, 0x400, encodedSize)) {
            ChatNotice(0x2e7, "Failed to encode \"too big chat\" error message.\n");
            return;
        }
    }

    // 7. Decode the final message for the hooks.
    g_ChatReader.ExtractTextFromBuffer(g_ChatText, 0x400, decodedSize,
                                         g_ChatSendBuffer, encodedSize);

    // 8-12. The routes: by byte 2 of the target, then by the channel ids.
    if (((target.m_ID >> 16) & 0xff) == 0) {
        SendPrivateChat(sender, target, senderWord, encodedSize);
        return;
    }
    if (target.m_ID == CHAT_ID_UNIVERSE) {
        SendUniverseChat(target, senderSlot, senderWord, encodedSize);
        return;
    }
    if (target.m_ID == CHAT_ID_SYSTEM) {
        SendSystemChat(target, senderSlot, systemID, encodedSize);
        return;
    }
    if (target.m_ID == CHAT_ID_LOCAL) {
        SendLocalChat(sender, target, senderSlot, senderWord, encodedSize);
        return;
    }
    if (target.m_ID == CHAT_ID_GROUP) {
        SendGroupChat(senderSlot, encodedSize);
        return;
    }

    ChatNotice(0x381, "Received message to unknown chat list. Ignoring.\n");
}

    // IChatServer::SubmitChat -- retail 0x06d191b0. Retail's FLChatServer.cpp lives in
    // FLChatServer.cpp; the body touches no member of IServerImpl.
void IServerImpl::SubmitChat(ChatID sender, unsigned long size, const void* data, ChatID target, int systemID) {
        Server_SubmitChat(sender, size, data, target, systemID);
    }

// Chat hooks -- RVAs 0xAF604, 0xAF608, 0xAF60C. Retail type void (__cdecl*)(unsigned short*,
// int) (VC6's wchar_t); the text is the decoded chat message (DAT_06d8e9b0).
typedef void (__cdecl *ChatHookFn)(wchar_t*, int);

SERVER_API ChatHookFn g_UniverseChatHook = nullptr;  // RVA 0xAF604

SERVER_API ChatHookFn g_PrivateChatHook = nullptr;   // RVA 0xAF608

SERVER_API ChatHookFn g_SystemChatHook = nullptr;    // RVA 0xAF60C
