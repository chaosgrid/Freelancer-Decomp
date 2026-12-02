// The chat input line and its background: target selection and cycling, drawing, key handling and
// sending the typed text. Declared in chat_text_input.h.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatTextInputDisplay.

#include "NeuroNet/Chat/chat_text_input.h"

#include "NeuroNet/Chat/chat_init.h"             // ChatChannelTable, g_ChatChannelTable, chat ids, ChatSetInputOpen
#include "Space/Effects/effect_vertex_batch.h"   // EffectVertexBatch (FUN_0046ebc0 / FUN_0046eab0 / FUN_0046e9c0)
#include "Interface/event_handler.h"  // HUDCmdRecord, HUDPostCommand (FUN_005763b0)
#include "Common/Fonts/ids_rdl.h"               // LoadIDsTextIntoRdl, RdlAppendNode, RdlClear
#include "Network/login_mgr.h"             // g_ChatServer (DAT_0067ecd4)
#include "Interface/win3d.h"                 // Win3DFindByName (FUN_0059da10)
#include "Common/misc_util.h"             // MiscUtilLoadTextureLibrary / MiscUtilReleaseTextureLibrary
#include "NeuroNet/nn_group_control.h"      // CNNGroupControl::m_GroupMembers
#include "Space/player_spawn.h"          // GetPlayerConnectionID (DAT_00673344)
#include "Interface/win3d_renderables.h"     // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/win_factory.h"

#include "DALib.h"                 // DALib::g_TextureLib
#include "server_pub.h"         // IChatServer
#include "dacom.h"                 // FDUMP, DACOM_CRC::GetCRC32
#include "render/shading.h"        // ITextureLibrary2
#include "string_ids.h"

#include <string.h>

// Retail DAT_0066d920 -- WINFACTORY<ChatTextInputDisplay> static (LAB_0045e270; Create
// FUN_0046be00).
CWinfactory<CChatTextInputDisplay> g_ChatTextInputDisplayFactory("ChatTextInputDisplay");

namespace
{
    // The target frame colours (RGBA bytes in memory order, read as one dword by FUN_00579870).
    unsigned char const g_ColorUniverse[4] = {0xff, 0xff, 0xff, 0xff};   // DAT_00611560
    unsigned char const g_ColorSystem[4] = {0x87, 0xc3, 0xe0, 0xff};     // DAT_00611564
    unsigned char const g_ColorLocal[4] = {0x3b, 0xbf, 0x1d, 0xff};      // DAT_00611568
    unsigned char const g_ColorPlayer[4] = {0x3b, 0xbf, 0x1d, 0xff};     // DAT_0061156c
    unsigned char const g_ColorGroup[4] = {0xff, 0x7e, 0xfd, 0xff};      // DAT_00611570
    unsigned char const g_ColorConsole[4] = {0x3b, 0xbf, 0x1d, 0xff};    // DAT_00611574

    wchar_t const g_TargetSpace[] = L" ";         // DAT_005cef90
    wchar_t const g_TargetUnknown[] = L" ????";   // u" ????" 0x005cef84
    wchar_t const g_TargetArrow[] = L"->";        // DAT_005cef58 via PTR_DAT_0061155c

    // DAT_0066d4e0 -- the 0x400-byte send buffer BinaryRDLWriter fills before SubmitChat.
    char g_ChatSendBuffer[0x400];

    // DAT_0066da84 +0x350: the group set's element count.
    bool ChatGroupIsEmpty()
    {
        CNNGroupControl* const group = g_ChatGroupControl;
        return group == nullptr || group->m_GroupMembers.empty();
    }
}

// ---------------------------------------------------------------------------------------------
// ChatBackground

ChatBackground::ChatBackground()
    // Inlined in FUN_0046be40.
    : m_Loaded(0)
    , m_LibraryHandle(-1)
    , m_TextureID(nullptr)
    , m_TileWidth(0.0f)
    , m_TileHeight(0.0f)
{
}

ChatBackground::~ChatBackground()
{
    // FUN_0045e3e0
    if (m_Loaded != 0)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(m_TextureID);        // slot 14 (+0x38)
        MiscUtilReleaseTextureLibrary(m_LibraryHandle);    // FUN_0041c830
        m_Loaded = 0;
    }
}

namespace
{
    // FUN_0045e470's texture-stage tables, {type, value} pairs up to a zero type: stage 0
    // DAT_005cee48 (COLOROP MODULATE, COLORARG1 TEXTURE, COLORARG2 DIFFUSE, ALPHAOP MODULATE,
    // ALPHAARG1 TEXTURE, ALPHAARG2 DIFFUSE), stage 1 DAT_005cee80 (both ops DISABLE, args
    // TEXTURE / CURRENT).
    struct ChatBgStageState
    {
        int type;
        int value;
    };
    ChatBgStageState const g_ChatBgStage0[] = {{D3DTSS_COLOROP, D3DTOP_MODULATE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE},
                                                 {D3DTSS_COLORARG2, D3DTA_DIFFUSE}, {D3DTSS_ALPHAOP, D3DTOP_MODULATE},
                                                 {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE},
                                                 {0, 0}};
    ChatBgStageState const g_ChatBgStage1[] = {{D3DTSS_COLOROP, D3DTOP_DISABLE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE},
                                                 {D3DTSS_COLORARG2, D3DTA_CURRENT}, {D3DTSS_ALPHAOP, D3DTOP_DISABLE},
                                                 {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_CURRENT},
                                                 {0, 0}};

    // DAT_00611578 -- the quad's vertex colour, copied byte by byte into the batch.
    unsigned char const g_ChatBgColor[4] = {0x00, 0x00, 0x80, 0xb0};

    // The vertex batch FUN_0045e470 builds on its stack; its destructor is FUN_0046e9c0.
    struct ChatBgBatch
    {
        ChatBgBatch()
        {
            batch.m_Type = 1;
            batch.m_Vertices = nullptr;
            batch.m_VertCount = 0;
            batch.m_Fvf = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
            batch.m_Indices = nullptr;
            batch.m_IndexCount = 0;
            batch.m_Pipeline = DALib::g_Pipeline;
            if (batch.m_Pipeline != nullptr)
                batch.m_Pipeline->AddRef();
            batch.m_Growth = 0x80;
            batch.m_VertCapacity = 0;
            batch.m_IndexCapacity = 0;
            batch.m_CloseLoop = 0;
            batch.m_StripMode = 0;
            batch.Pad2A = 0;
            batch.Pad2B = 0;
            batch.m_StripCounter = 0;
            batch.m_V = 0.0f;
            batch.m_U = 0.0f;
            batch.m_ColorR = g_ChatBgColor[0];
            batch.m_ColorG = g_ChatBgColor[1];
            batch.m_ColorB = g_ChatBgColor[2];
            batch.m_ColorA = g_ChatBgColor[3];
        }
        ~ChatBgBatch() { batch.Destroy(); } // FUN_0046e9c0

        EffectVertexBatch batch;

    private:
        ChatBgBatch(ChatBgBatch const&) = delete;
        ChatBgBatch& operator=(ChatBgBatch const&) = delete;
    };
}

bool ChatBackground::Draw(float const* orientation, float width, float height)
{
    // FUN_0045e470. x87: only an equal compare with 0.0f (DAT_005c7474) leaves; unordered goes
    // on.
    if (m_TileWidth == 0.0f)
        return false;
    if (m_TileHeight == 0.0f)
        return false;
    if (m_Loaded == 0)
        return false;

    // Retail re-reads DALib::g_Pipeline for every call.
    DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_SRCBLEND, 5);
    DALib::g_Pipeline->SetRenderState(D3DRS_DESTBLEND, 6);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);

    // The two stage tables; the first type is the constant 1, each next type from the table
    // until a zero one.
    {
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        ChatBgStageState const* entry = g_ChatBgStage0;
        int type = D3DTSS_COLOROP;
        for (;;)
        {
            pipe->SetTextureStageState(0, type, entry->value);
            type = entry[1].type;
            ++entry;
            if (type == 0)
                break;
        }
    }
    {
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        ChatBgStageState const* entry = g_ChatBgStage1;
        int type = D3DTSS_COLOROP;
        for (;;)
        {
            pipe->SetTextureStageState(1, type, entry->value);
            type = entry[1].type;
            ++entry;
            if (type == 0)
                break;
        }
    }
    // Stage 0 ADDRESSU / ADDRESSV = WRAP.
    DALib::g_Pipeline->SetTextureStageState(0, 0xd, 1);
    DALib::g_Pipeline->SetTextureStageState(0, 0xe, 1);

    unsigned long frame[5];
    if (DALib::g_TextureLib->GetTextureFrame(m_TextureID, 0, frame) == 0)
        DALib::g_Pipeline->SetTextureStageTexture(0, reinterpret_cast<void*>(frame[0]));

    DALib::g_Pipeline->SetModelview((const Transform*)orientation);

    ChatBgBatch local;
    EffectVertexBatch* const batch = &local.batch;
    batch->Reset();                                  // FUN_0046ebc0

    // A triangle list (type 4) in quad mode -- FUN_0046eab0 turns the fourth vertex into two
    // triangles. UV repeats the tile over the box from (0, 0) to (Width, -Height).
    float const v1 = height / m_TileHeight;
    batch->m_Type = D3DPT_TRIANGLELIST;
    batch->m_CloseLoop = 0;
    batch->m_StripMode = 1;
    batch->m_U = 0.0f;
    batch->m_V = v1;
    batch->Append(0.0f, 0.0f, 0.0f);

    batch->m_U = width / m_TileWidth;
    batch->m_V = v1;
    batch->Append(width, 0.0f, 0.0f);

    batch->m_V = 0.0f;
    batch->m_U = width / m_TileWidth;
    float const bottom = -height;
    batch->Append(width, bottom, 0.0f);

    batch->m_U = 0.0f;
    batch->m_V = 0.0f;
    batch->Append(0.0f, bottom, 0.0f);

    // A closed batch (+0x28) repeats its first vertex at the end.
    int count = batch->m_VertCount;
    if (count == 0)
        return true;

    if (batch->m_CloseLoop != 0)
    {
        batch->m_Vertices[count] = batch->m_Vertices[0];
        ++count;
        batch->m_VertCount = count;
    }
    if (batch->m_Pipeline != nullptr)
    {
        batch->m_Pipeline->DrawPrimitive(batch->m_Type, batch->m_Fvf, batch->m_Vertices,
                                       (unsigned)count, nullptr);
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// ChatTextInputDisplay

CChatTextInputDisplay::CChatTextInputDisplay()
    // FUN_0046be40. Retail does NOT initialise +0x530..+0x539 (Create sets +0x538 / +0x539 and,
    // with a table, +0x530); the port zeroes them (see Update).
    : m_Table(nullptr)
    , m_TableGeneration(0)
    , m_DrawBackground(0)
    , m_CloseAfterSend(0)
    , m_Target(0)
{
}

CChatTextInputDisplay::~CChatTextInputDisplay()
{
    // FUN_0046c640.
}

bool CChatTextInputDisplay::Create(CWin3D* newParent, void* /*Data*/)
{
    // FUN_0045eee0.
    bool const result = CRichTextWin::Create(newParent, nullptr);   // FUN_0057b5a0

    m_DrawFrame = 1;                              // +0x402
    m_DrawBackground = 1;                         // +0x538
    m_CloseAfterSend = 0;                         // +0x539
    m_Background.m_TileWidth = 0.08f;                // +0x55c = 0x3da3d70a
    m_Background.m_TileHeight = 0.0533f;             // +0x560 = 0x3d5a740d
    m_Background.m_Name.assign("ChatBackground");    // +0x540 (s_ChatBackground_005cf030)

    m_NormWidth = 0.46f;                           // DAT_005ceedc
    m_NormHeight = 0.065f;                         // DAT_005ceee0

    // The five target prefixes -- the IDS text with its last paragraph stripped, or
    // JustifyNode(1) + the English debug text.
    LoadIDsTextIntoRdl(IDS_CHAT_SYSTEM, m_PrefixSystem, L"DEBUG - system");       // +0x56c
    LoadIDsTextIntoRdl(IDS_CHAT_LOCAL, m_PrefixLocal, L"DEBUG - local");         // +0x578
    LoadIDsTextIntoRdl(IDS_CHAT_GROUP, m_PrefixGroup, L"DEBUG - group");         // +0x584
    LoadIDsTextIntoRdl(IDS_CHAT_CONSOLE, m_PrefixConsole, L"DEBUG - console");     // +0x590
    LoadIDsTextIntoRdl(IDS_CHAT_UNIVERSE, m_PrefixUniverse, L"DEBUG - universe");   // +0x59c

    if (g_ChatChannelTable != nullptr)
        m_Table = g_ChatChannelTable;
    SetFixedStyle(true);                 // FUN_0057bdd0(1)
    SetTarget(CHAT_ID_CHANNEL1);         // FUN_0045eaf0(&DAT_0066da40)
    RebuildDisplay();                    // FUN_0057d330

    // DAT_005c75e0 = 0.5f.
    float const halfW = m_NormWidth * 0.5f;
    float const halfH = m_NormHeight * 0.5f;
    m_HalfExtents = {halfW, halfH, 0.0f};
    m_HitOffset = {halfW, halfH, 0.0f};
    m_DrawLayer = 7;
    m_DrawSubLayer = 7;
    return result;
}

void CChatTextInputDisplay::SetTarget(ChatID const& id)
{
    // FUN_0045eaf0. A player target uses its name from the channel table ("????" text when
    // there is no table).
    wchar_t const* text = g_TargetSpace;
    unsigned short style = 0;
    RenderDisplayList const* name = nullptr;
    unsigned char const* color = nullptr;
    if (id.m_ID == CHAT_ID_CHANNEL1.m_ID)
    {
        style = TEXT_STYLE_CHAT_SYSTEM;
        name = &m_PrefixSystem;
        color = g_ColorSystem;
    }
    else if (id.m_ID == CHAT_ID_CHANNEL2.m_ID)
    {
        style = TEXT_STYLE_CHAT_LOCAL;
        name = &m_PrefixLocal;
        color = g_ColorLocal;
    }
    else if (id.m_ID == CHAT_ID_CHANNEL3.m_ID)
    {
        style = TEXT_STYLE_CHAT_GROUP;
        name = &m_PrefixGroup;
        color = g_ColorGroup;
    }
    else if (id.m_ID == CHAT_ID_CHANNEL0.m_ID)
    {
        style = TEXT_STYLE_CHAT_UNIVERSE;
        name = &m_PrefixUniverse;
        color = g_ColorUniverse;
    }
    else if (id.m_ID == CHAT_ID_NONE.m_ID)
    {
        style = TEXT_STYLE_CHAT_CONSOLE;
        name = &m_PrefixConsole;
        color = g_ColorConsole;
    }
    else
    {
        style = TEXT_STYLE_CHAT_PLAYER;
        if (m_Table != nullptr)
            name = m_Table->FindName(id);
        else
            text = g_TargetUnknown;
        color = g_ColorPlayer;
    }

    unsigned long colorWord = 0;
    memcpy(&colorWord, color, sizeof(colorWord));
    SetFrameColor(&colorWord);
    m_Target = id;

    RdlClear(m_Prefix);
    {
        CStyleNode const node(style);
        ChatAppendNodeClone(m_Prefix, node);
    }
    {
        CTextNode const node(text, -1);
        ChatAppendNodeClone(m_Prefix, node);
    }

    if (name != nullptr)
        ChatAppendRdlCopy(m_Prefix, *name);

    {
        CTextNode const node(g_TargetArrow, -1);
        ChatAppendNodeClone(m_Prefix, node);
    }

    RdlClear(m_FixedStyle);
    {
        CStyleNode const node(style);
        ChatAppendNodeClone(m_FixedStyle, node);
    }
}

void CChatTextInputDisplay::NextTarget()
{
    // FUN_0045e800. Retail does not test Table for null.
    ChatID const own(GetPlayerConnectionID() & 0xffff);
    ChatID result(0);

    if (m_Target.m_ID == CHAT_ID_CHANNEL1.m_ID)
    {
        // From the first entry, the first player that is not us; the system channel when there
        // is none.
        result = CHAT_ID_CHANNEL1;
        for (ChatChannelTable::NameMap::iterator it = m_Table->m_Names.begin();
             it != m_Table->m_Names.end(); ++it)
        {
            unsigned const key = it->first;
            if (((key >> 16) & 0xff) != 0)
                continue;
            if (key == own.m_ID)
                continue;
            result = ChatID(key);
            break;
        }
    }
    else if (m_Target.m_ID == CHAT_ID_CHANNEL3.m_ID)
    {
        result = CHAT_ID_CHANNEL1;
    }
    else
    {
        // From the current target onwards, the next entry that is not us (a channel counts);
        // past the last one, the group channel. An unknown target leaves {0, 0, 0}.
        ChatChannelTable::NameMap::iterator it = m_Table->m_Names.find(m_Target.m_ID);
        if (it != m_Table->m_Names.end())
        {
            for (;;)
            {
                ++it;
                if (it == m_Table->m_Names.end())
                {
                    result = CHAT_ID_CHANNEL3;
                    break;
                }
                if (it->first == own.m_ID)
                    continue;
                result = ChatID(it->first);
                break;
            }
        }
    }

    // The group channel only with a non-empty group.
    if (result.m_ID == CHAT_ID_CHANNEL3.m_ID && ChatGroupIsEmpty())
        result = CHAT_ID_CHANNEL1;
    SetTarget(result);
}

void CChatTextInputDisplay::PrevTarget()
{
    // FUN_0045e940. Retail does not test Table for null.
    ChatID const own(GetPlayerConnectionID() & 0xffff);
    ChatID result(0);

    if (m_Target.m_ID == CHAT_ID_CHANNEL1.m_ID && !ChatGroupIsEmpty())
    {
        result = CHAT_ID_CHANNEL3;
    }
    else if (m_Target.m_ID == CHAT_ID_CHANNEL3.m_ID || m_Target.m_ID == CHAT_ID_CHANNEL1.m_ID)
    {
        // From the last entry backwards; a channel stops the walk, the first player that is
        // not us wins; the system channel otherwise.
        result = CHAT_ID_CHANNEL1;
        ChatChannelTable::NameMap::iterator it = m_Table->m_Names.end();
        while (it != m_Table->m_Names.begin())
        {
            --it;
            unsigned const key = it->first;
            if (((key >> 16) & 0xff) != 0)
                break;
            if (key != own.m_ID)
            {
                result = ChatID(key);
                break;
            }
        }
    }
    else
    {
        // From the current target backwards, the same rules. Stepping back from the first
        // entry lands on the head (end) and stops.
        result = CHAT_ID_CHANNEL1;
        ChatChannelTable::NameMap::iterator it = m_Table->m_Names.find(m_Target.m_ID);
        if (it != m_Table->m_Names.end())
        {
            while (it != m_Table->m_Names.begin())
            {
                --it;
                unsigned const key = it->first;
                if (((key >> 16) & 0xff) != 0)
                    break;
                if (key != own.m_ID)
                {
                    result = ChatID(key);
                    break;
                }
            }
        }
    }

    if (result.m_ID == CHAT_ID_CHANNEL3.m_ID && ChatGroupIsEmpty())
        result = CHAT_ID_CHANNEL1;
    SetTarget(result);
}

void CChatTextInputDisplay::Update()
{
    // FUN_0045f5e0: when the channel table changed since the last look and the current target
    // is no longer in it, fall back to the system channel -- on the "CTID" line as well as on
    // this one (they are the same object in practice) -- and rebuild.
    ChatChannelTable* const current = m_Table;
    if (current != nullptr && m_TableGeneration != current->m_Generation)
    {
        if (current->m_Names.find(m_Target.m_ID) == current->m_Names.end())
        {
            ChatID const fallback = CHAT_ID_CHANNEL1;
            g_ChatInputTarget = fallback;    // DAT_0066d3fc
            CWin3D* const found = Win3DFindByName("CTID");   // FUN_0059da10, name 0x005cf04c
            if (found != nullptr)
            {
                CChatTextInputDisplay* const input = static_cast<CChatTextInputDisplay*>(found);
                input->SetTarget(fallback);
                input->RebuildDisplay();
            }
            RebuildDisplay();
        }
        m_TableGeneration = m_Table->m_Generation;
    }
    CRichTextEditWin::Update();   // FUN_0057c360
}

void CChatTextInputDisplay::Draw()
{
    // FUN_0045f4f0
    Win3DFlushBeforeOverlayDraw();   // FUN_0045a9f0
    if (m_DrawBackground != 0)
    {
        if (m_Background.m_Loaded == 0)
        {
            // FUN_0041c7e0 loads the library; the texture is looked up by the CRC of the
            // background's name.
            std::string path = g_ChatImageRoot;
            path.append("chat.txm");
            m_Background.m_LibraryHandle = MiscUtilLoadTextureLibrary(path.c_str());
            struct TextureQuery
            {
                char const* name;
                unsigned long crc;
            } query;
            query.name = m_Background.m_Name.c_str();
            query.crc = DACOM_CRC::GetCRC32(query.name);
            if (DALib::g_TextureLib->FindTextureByCRC(&query, &m_Background.m_TextureID) == 0)
                m_Background.m_Loaded = 1;
        }
        // Drawn whether or not the load succeeded.
        m_Background.Draw(&m_Orientation.e[0][0], m_NormWidth, m_NormHeight);   // FUN_0045e470
    }
    CRichTextEditWin::Draw();   // FUN_0057c440
}

bool CChatTextInputDisplay::OnKeyDown(HUDCmdRecord const* record)
{
    // FUN_0045f700: key-downs of an active line only.
    if (record->keyDown != 0 && (m_Flags & WIN3D_ACTIVE) != 0)
    {
        switch (record->key)
        {
        case VK_RETURN:
        {
            // A non-empty line is serialised and submitted; the line is cleared either way, and
            // a line opened for one message closes.
            if (GetText(nullptr, 0) > 0)
            {
                unsigned outSize = 0;
                if (m_Writer.WriteBuffer(m_TextDisplay, g_ChatSendBuffer, 0x400, outSize))
                {
                    IChatServer* const chatServer = g_ChatServer;
                    if (chatServer != nullptr)
                    {
                        chatServer->SubmitChat(ChatID(GetPlayerConnectionID() & 0xffff), outSize,
                                               g_ChatSendBuffer, m_Target, -1);
                    }
                }
            }
            ClearText();
            if (m_CloseAfterSend != 0)
            {
                ChatSetInputOpen(false);
                m_CloseAfterSend = 0;
            }
            return true;
        }
        case VK_ESCAPE:
            ClearText();
            ChatSetInputOpen(false);
            return true;
        case VK_UP:
            PrevTarget();
            RebuildDisplay();
            return true;
        case VK_DOWN:
            NextTarget();
            RebuildDisplay();
            return true;
        default:
            break;
        }
    }
    return CRichTextEditWin::OnKeyDown(record);
}

void CChatTextInputDisplay::OnActivated()
{
    // LAB_0045f6a0 (on the +0x498 face).
    RegisterEvent(USER_PAUSE);
}

void CChatTextInputDisplay::OnDeactivating()
{
    // LAB_0045f6b0.
    UnregisterEvent(USER_PAUSE);
}

bool CChatTextInputDisplay::OnEvent(unsigned msgID)
{
    // FUN_0045f6c0 (this = the face): 0x14 clears and closes the line and posts 0x14 on.
    if (msgID != USER_PAUSE)
        return CRichTextEditWin::OnEvent(msgID);
    ClearText();
    ChatSetInputOpen(false);
    HUDPostCommand(USER_PAUSE, 0);
    return true;
}
