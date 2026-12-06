// MsgWin, the chat message window: its factory and members, and the chat functions that show,
// place, build and destroy it. CMsgWin is declared in MsgWin.h, the functions in ChatInit.h.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp.

#include "MsgWin.h"

#include "Core/Player.h"         // GetPlayerRepVibeRetail (FUN_004c4670)
#include "Common/Fonts/IDsStrings.h"  // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Space/PlayerSpawn.h"        // GetPlayerConnectionID (DAT_00673344)
#include "Interface/WinFactory.h"     // CWinfactory, WinFactoryCreate (FUN_0059db20)
#include "Interface/Win3D.h"           // CWin3D::DeleteTree (FUN_0043d2a0)

#include "Common/Reputation.h"         // the changed-affiliation map, Vibe::GetAffiliation, GetName

#include <ctime>
#include <map>

void ChatShowMsgWin(bool show)
{
    // FUN_0046a4a0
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
            if ((unsigned)(nowMs - store->GetLastClockMs()) >
                (unsigned)store->GetMaxAgeMs())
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
    g_ChatMsgWin->ShowAndActivate();
    g_ChatMsgWin->SetDrawFrame(false);
    g_ChatMsgWin->SetAlignMode(RICH_ALIGN_BOTTOM);
    g_ChatMsgWin->SetAutoScrollbar(false);
}
