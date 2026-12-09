// MsgWin, the chat message window: its factory and members, and the chat functions that show,
// place, build and destroy it. CMsgWin is declared in MsgWin.h, the functions in ChatInit.h.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp.

#include "MsgWin.h"

#include "Core/Player.h"
#include "Common/Fonts/IDsStrings.h"
#include "Space/PlayerSpawn.h"
#include "Interface/WinFactory.h"
#include "Interface/Win3D.h"

#include "Common/Reputation.h"         // the changed-affiliation map, Vibe::GetAffiliation, GetName

#include <ctime>
#include <map>

// Retail: 0x0046a4a0
void ChatShowMsgWin(bool show)
{
    g_ChatMsgWinWanted = show;
    if (show)
    {
        if (g_ChatMsgWin != nullptr)
            g_ChatMsgWin->ShowAndActivate();
    }
    else
    {
        if (g_ChatMsgWin != nullptr)
            g_ChatMsgWin->HideAndDeactivate();
    }
}

void ChatDestroyMsgWin()
{
    // FUN_0046b650: FUN_0043d2a0 inlined on DAT_0066da80.
    if (g_ChatMsgWin == nullptr)
        return;
    CWin3D::DeleteTree(g_ChatMsgWin);
    g_ChatMsgWin = nullptr;
}

// Retail: 0x0046b450
void ChatPlaceMsgWinForTrade(int mode)
{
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

// Retail: 0x0046c4c0
CMsgWin::~CMsgWin()
{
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

// Retail: 0x0046c1d0
void CMsgWin::Update()
{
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
            int const playerVibe = GetPlayerRepVibe();
            Reputation::Vibe::GetAffiliation(playerVibe, current, false);
            if (lost != 0xffffffff)
            {
                wchar_t name[0x80];
                if (GetIDsStringWWithRawFallback(Reputation::GetName(lost), name, 0x80) == 0)
                    name[0] = 0;
                ChatPostLostAffiliation(name);
            }
            if (current == 0xffffffff)
                continue;

            wchar_t name[0x80];
            if (GetIDsStringWWithRawFallback(Reputation::GetName(current), name, 0x80) == 0)
                name[0] = 0;
            ChatPostNewAffiliation(name);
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
            if ((unsigned)(nowMs - store->LastClockMs) >
                (unsigned)store->MaxAgeMs)
                store->RebuildRecent();
        }
        if (m_SnapshotGeneration != m_Snapshot->Generation)
            RefreshFromSnapshot();
    }
    CRichTextWin::Update();
}

// Retail: 0x0046c410
void CMsgWin::RefreshFromSnapshot()
{
    if (m_Snapshot == nullptr)
        return;
    ClearContent();
    CRDLRefNode ref(m_Snapshot->Display);
    AppendNode(ref);
    m_SnapshotGeneration = m_Snapshot->Generation;
}

// Retail: 0x0046b580
void ChatCreateMsgWin()
{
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
    g_ChatMsgWin->SetSnapshot(g_ChatRecentMessages);
    g_ChatMsgWin->SetSnapshotGeneration(0);
    g_ChatMsgWin->ShowAndActivate();
    g_ChatMsgWin->SetDrawFrame(false);
    g_ChatMsgWin->SetAlignMode(RICH_ALIGN_BOTTOM);
    g_ChatMsgWin->SetAutoScrollbar(false);
}
