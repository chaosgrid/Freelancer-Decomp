// The mission log: the mad-lib formatter of its text, the history and pending lists, the four
// windows with their factories and the server message handlers that feed them. See
// NNStoryStar.h.
//
// Retail: freelancer.exe, Client\nn\NN_StoryStar.cpp (004b9890..004bd5d0).

#include "NNStoryStar.h"

#include "Server/Pub.h"                 // MissionMessageType

#include "BestPath.h"            // g_BestPaths (DAT_00672950), BestPathGetWaypoint(Count)
#include "Core/ClientState.h"         // QueueLoadGameCharacter (FUN_005b2c70)
#include "Common/Fonts/FontString.h"          // FontString (+0x28 m_LayoutGen, +0x30 m_MultiLine)
#include "Core/FrameTimer.h"           // GetClientFrameTimeCapped (FUN_0042d680), ShouldSkipLocalServerTick
#include "Interface/EventHandler.h" // HUDPostCommand (FUN_005763b0)
#include "Space/HUD/HUDTarget.h"           // HUDIsMousePickBlocked (FUN_0045a740)
#include "Common/Fonts/IDsRdl.h"              // RdlAppendNode, AppendTextMaybeXMLRdl, LoadIDsIntoRdl
#include "Common/Fonts/IDsStrings.h"          // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/MiscUtil.h"           // FormatGroupedNumber (FUN_004779a0)
#include "Common/Mouse.h"        // Get/SetClientMouseCursorDrawFlag, MouseSetCursor
#include "KnowledgeMap.h"        // KnowledgeMapRevealFmtStr (FUN_00459950)
#include "Network/LoginMgr.h"            // g_LoginMgr (DAT_0067e7b8), g_Server (DAT_0067ecd0)
#include "Core/MainCommandHandler.h" // SetClientQuitRequested (FUN_005b2c50)
#include "Interface/Pages/MenuNavState.h"     // MenuNavSetIntroModeRequest (FUN_00564b10)
#include "Interface/UISounds.h"         // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "GameFlow/NavBar.h"              // NavBarCloseService (FUN_004424f0), NavBarHasServiceWindow (FUN_00442720)
#include "NeuroNet/NNArrivalText.h"      // CNNArrivalText::IsCaptionVisible (FUN_0045b2c0)
#include "NeuroNet/NNLoadSave.h"         // OpenNNLoadSave (FUN_00488970)
#include "NeuroNet/NNMainButton.h"       // NN_MainButton, g_NNKeepPanelOpen (DAT_0066d359)
#include "NeuroNet/NNModal.h"             // g_NNMainButton, g_NNScreenUp, NNFloatBits, ...
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"      // g_NNTextScratchA / B (DAT_0066dc60 / DAT_0066fc60)
#include "Interface/Controls/UIPulse.h"          // g_NNPaletteCyan
#include "Space/PlayerSpawn.h"         // GetPlayerConnectionID (DAT_00673344)
#include "Interface/Controls/RichDisplay.h"
#include "Network/ServerConnect.h"       // ShutdownServerConnection (FUN_005a8260)
#include "Space/Letterbox.h"      // SetLetterboxTarget (FUN_0041a0f0), IsLetterboxVisible
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"        // ChatTextStyle
#include "Interface/Controls/NNButtonControl.h"

#include "Common/Goods.h"         // GoodList::find_by_id
#include "Common/Reputation.h"    // Reputation::get_name, Reputation::Vibe::GetName
#include "Server/Pub.h"        // IServer::SetMissionLog (slot 76)
#include "Common/CmnMisc.h"          // SinglePlayer
#include "Common/Universe.h"      // Universe::get_system / get_base / get_zone
#include "DACOM/DACOM.h"                // FDUMP
#include "Resources/StringIDs.h"
#include "Port/MsvcrtCompat.h"          // MsvcrtWtoi (the formatter's digits)

#include <stdint.h>
#include <string.h>
#include <wchar.h>

FmtStr::Val const* FmtStrFindValue(FmtStr const* fmt, unsigned char index, unsigned short tag)
{
    // Retail FUN_004ba830 (NN_StoryStar.cpp, cdecl): the first Val of Fmt's list whose TypeTag
    // (+0x08) equals Tag and whose Flags byte (+0x0a) equals Index; null when none does.
    for (FmtStr::Val const* node = fmt->m_Head; node != nullptr; node = node->m_Next)
    {
        if (node->m_TypeTag == tag && node->m_Flags == index)
            return node;
    }
    return nullptr;
}

namespace
{
    // The escape switch's "Override" term for 'I' and 'L'.
    inline unsigned int PositiveOverride(int override)
    {
        return override > 0 ? (unsigned int)override : 0;
    }
}

int FormatFmtStrMadLib(FmtStr const* fmt, wchar_t* dest, int destChars, bool includeMission)
{
    // Retail FUN_004ba860 (NN_StoryStar.cpp, cdecl, 0x20dc-byte frame). Fmt->MadLibId names an
    // ids string that is the TEMPLATE; its '%' escapes are expanded against Fmt's Val list.
    // Every ids load below is FUN_004347e0 into the cursor with the room left, the FDUMP
    // "Failed to load ids" at line 0x2b3 on a zero result, and the end-of-buffer rewrite --
    // FUN_004bb140's body (AppendIDsStringOrWarn), written out inline at most sites.
    wchar_t* const end = dest + destChars;
    if (fmt->m_MadLibID == 0)
    {
        *dest = L'\0';
        return 0;
    }

    // The result is not tested.
    wchar_t templateObject[0x1000];
    GetIDsStringWWithRawFallback(fmt->m_MadLibID, templateObject, 0x1000);

    wchar_t* cursor = dest;
    wchar_t const* src = templateObject;
    bool escape = false;
    wchar_t ch = *src;
    while (ch != L'\0')
    {
        ++src;
        if (ch == L'%')
        {
            // The next character is an escape code; "%%" sets the flag again.
            escape = true;
            ch = *src;
            continue;
        }
        if (!escape)
        {
            // A literal, re-terminated after every character. Retail stores it with no room test
            // (004bb05d); the port drops a literal that would leave no room for the terminator.
            if (cursor + 1 < end)
            {
                *cursor = ch;
                ++cursor;
                *cursor = L'\0';
            }
            ch = *src;
            continue;
        }

        // Up to 64 decimal digits after the code, _wtoi'd into the byte index.
        wchar_t digits[0x41];
        int digitCount = 0;
        while (*src >= L'0' && *src <= L'9' && digitCount < 0x40)
        {
            digits[digitCount] = *src;
            ++src;
            ++digitCount;
        }
        digits[digitCount] = L'\0';
        unsigned char const index = (unsigned char)MsvcrtWtoi(digits);

        // "v<digit>" -- the digit is the LOW BYTE of the next wchar, compared signed.
        int override = -1;
        if (*src == L'v')
        {
            signed char const next = (signed char)(src[1] & 0xff);
            if (next >= '0' && next <= '9')
            {
                override = next - '0';
                src += 2;
            }
        }

        // Switch byte table 0x004bb0ec.
        FmtStr::Val const* found = nullptr;
        switch (ch)
        {
        case L'!':
            // The nested FmtStr into the rest of the buffer with the same flag.
            found = FmtStrFindValue(fmt, index, L'!');
            if (found != nullptr)
            {
                cursor += FormatFmtStrMadLib(found->subtree, cursor,
                                             (int)(end - cursor), includeMission);
            }
            break;

        case L'M':
            // Only with the flag, then the generic path below.
            if (!includeMission)
                break;
            // fall through
        case L'B':
        case L'G':
        case L'R':
        case L'S':
        case L's':
            // The value's ids, skipped when it is 2.
            found = FmtStrFindValue(fmt, index, (unsigned short)ch);
            if (found != nullptr && found->value != 2)
                AppendIDsStringOrWarn(&cursor, end, found->value);
            break;

        case L'F':
            // With an override, the faction's Override-th alternative name.
            found = FmtStrFindValue(fmt, index, L'F');
            if (found != nullptr)
            {
                if (override < 0)
                    AppendIDsStringOrWarn(&cursor, end, found->value);
                else
                    AppendIDsStringOrWarn(&cursor, end,
                                          found->value + override * 0x64 + 0x202fa);
            }
            break;

        case L'd':
            // FUN_004779a0.
            found = FmtStrFindValue(fmt, index, L'd');
            if (found != nullptr)
            {
                wchar_t number[0x20];
                FormatGroupedNumber(number, (int)found->value, 0x1f);
                size_t const length = wcslen(number);
                if (cursor + length < end)
                {
                    wcscat(cursor, number);
                    cursor += length;
                }
            }
            break;

        case L'Z':
            // A zone id below 0x40 is a sector -- "sector" (0x331b), a space (ids 1), the column
            // letter and the row digit; anything else is the zone's own ids.
            found = FmtStrFindValue(fmt, index, L'Z');
            if (found != nullptr)
            {
                unsigned int const zone = found->value;
                if (override < 0)
                {
                    if (zone >= 0x40)
                    {
                        AppendIDsStringOrWarn(&cursor, end, zone);
                    }
                    else
                    {
                        AppendIDsStringOrWarn(&cursor, end, IDS_SECTOR_PREFIX);
                        AppendIDsStringOrWarn(&cursor, end, IDS_BLANK);
                        AppendIDsStringOrWarn(&cursor, end, (zone & 7) + 0x514);
                        AppendIDsStringOrWarn(&cursor, end, ((zone >> 3) & 7) + 0x506);
                    }
                }
                else
                {
                    if (zone >= 0x40)
                    {
                        AppendIDsStringOrWarn(&cursor, end, zone + override * 0xc8 + 0x11349);
                    }
                    else
                    {
                        AppendIDsStringOrWarn(&cursor, end, override * 0xc8 + 0x50fa0);
                        AppendIDsStringOrWarn(&cursor, end, IDS_BLANK);
                        AppendIDsStringOrWarn(&cursor, end, (zone & 7) + 0x514);
                        AppendIDsStringOrWarn(&cursor, end, ((zone >> 3) & 7) + 0x506);
                    }
                }
            }
            break;

        case L'I':
            found = FmtStrFindValue(fmt, index, L'I');
            if (found != nullptr)
            {
                AppendIDsStringOrWarn(&cursor, end,
                                      found->value + PositiveOverride(override) * 0x64 +
                                          0x507d0);
            }
            break;

        case L'L':
            found = FmtStrFindValue(fmt, index, L'L');
            if (found != nullptr)
            {
                AppendIDsStringOrWarn(&cursor, end,
                                      found->value + PositiveOverride(override) * 0x64 +
                                          0x50bb8);
            }
            break;

        default:
            // Every other code emits nothing.
            break;
        }

        escape = false;
        ch = *src;
    }
    if (cursor == end)
    {
        --cursor;
        *cursor = L'\0';
    }
    return (int)(cursor - dest);
}

void AppendIDsStringOrWarn(wchar_t** inOutCursor, wchar_t* end, unsigned int ids)
{
    // Retail FUN_004bb140 (cdecl).
    wchar_t* cursor = *inOutCursor;
    unsigned int remainingChars = (unsigned int)(end - cursor);
    unsigned int copied = GetIDsStringWWithRawFallback(ids, cursor, (int)remainingChars);
    if (copied == 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to load ids: %u",
              "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_StoryStar.cpp", 0x2b3, ids);
    }
    cursor += copied;
    if (cursor == end)
    {
        // Buffer completely filled: retail rewinds one wchar, zero-terminates it, then restores
        // the cursor to pEnd so the caller still sees the buffer as "full".
        cursor -= 1;
        *cursor = L'\0';
        cursor += 1;
    }
    *inOutCursor = cursor;
}

// ---------------------------------------------------------------------------------------------
// The data model (static initializers LAB_004b9950 / LAB_004b9a00 / LAB_004b9ab0; the atexit
// bodies LAB_004b9990 / LAB_004b9a40 / LAB_004b9b10 are the lists' and the FmtStr's dtors).

std::list<FmtStr> g_StoryStarHistory;                    // DAT_00672330
std::list<FmtStr> g_StoryStarPending;                    // DAT_00672324
FmtStr g_StoryStarLastObjective;                         // DAT_0067230c
unsigned char g_StoryStarHasLastObjective = 0;          // DAT_00672404
CMissionObjectiveWindow* g_MissionObjectiveWindow = nullptr; // DAT_00672400
CNNStoryStar* g_NNStoryStar = nullptr;        // DAT_006723fc
float g_StoryStarIdleTime = 0.0f;                        // DAT_00672408
int g_StoryStarRankUp = 0;                               // DAT_0067240c

// The four WINFACTORY statics (LAB_004b9890 / LAB_004b98c0 / LAB_004b98f0 / LAB_004b9920, each
// with its atexit thunk to FUN_00579380).
CWinfactory<CNNStoryStar> g_NNStoryStarFactory("NeuroNetStoryStar");       // DAT_006723c0
CWinfactory<CMissionObjectiveWindow> g_MissionObjectiveWindowFactory("MissionObjectiveWindow"); // DAT_00672394
CWinfactory<CMissionLogMoveToNNWindow> g_MissionLogMoveToNNWindowFactory("MissionLogMoveToNNWindow"); // DAT_00672368
CWinfactory<CMissionLogMoveFromNNWindow> g_MissionLogMoveFromNNWindowFactory("MissionLogMoveFromNNWindow"); // DAT_0067233c

namespace
{
    char const g_StoryStarFrameMesh[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp"; // 005ce994
    char const g_StoryStarCloseMesh[] = "Interface\\NeuroNet\\Inventory\\x.3db";              // 005d01d0
    char const g_StoryStarIconMesh[] = "interface\\NeuroNet\\icons\\NN_storystar.3db";        // 005cec64
    char const g_SelectSound[] = "ui_select_item";                                           // 005ced30
    char const g_ButtonTextStyle[] = "ButtonText";                                           // 005d0410

    // The mad-lib ids the data model tests.
    unsigned const IDS_DEFERRED_OBJECTIVE = 0x549c; // kept aside, never queued (FUN_004b9f90)
    unsigned const IDS_RANK_UP = 0x3d3;             // the rank-up banner (FUN_004bc990)
    unsigned const IDS_NO_LAST_OBJECTIVE = 0x762;    // not remembered by FUN_004bb6b0
    unsigned const IDS_LOG_HEADING = 0x723;         // highlighted without a prefix (FUN_004bc2a0)

    // The first of the windows the banner and the driver yield to (0x004bb3ae, 0x004bb46c,
    // 0x004bca4a): the mission message, the trade window, the scanner and the commodity list.
    bool StoryStarMissionMessageUp()
    {
        return Win3DFindByName("NeuroNetMissionMessage") != nullptr;
    }

    // The clone-into-list idiom: the insert clones the clone again and the first is deleted.
    void AppendNodeClone(RenderDisplayList& list, CRDLNode const& node)
    {
        CRDLNode* const temp = node.Clone();
        RdlAppendNode(list, temp->Clone());
        delete temp;
    }

    // IServer slot 76 SetMissionLog -- the three single-player sends (0x004ba118, 0x004ba1e1,
    // 0x004ba407).
    void StoryStarSendMissionLog(int type, FmtStr const* text)
    {
        int const size = PackMissionLogData(type, text,
                                            reinterpret_cast<unsigned char*>(g_NNTextScratchB),
                                            g_NNTextScratchCapacity * 2);
        g_Server->SetMissionLog(GetPlayerConnectionID(),
                                reinterpret_cast<unsigned char*>(g_NNTextScratchB), size);
    }
}

// ---------------------------------------------------------------------------------------------
// The cdecl data-model functions.

void StoryStarSetRankUp(int rank)
{
    // FUN_004b9b20
    g_StoryStarRankUp = rank;
}

void StoryStarForgetLastObjective()
{
    // FUN_004b9b30
    g_StoryStarHasLastObjective = 0;
}

void StoryStarRequeueLastObjective()
{
    // FUN_004b9b40: a remembered objective, nothing pending and no banner -> a copy of it at
    // the back of the pending list.
    if (g_StoryStarHasLastObjective == 0)
        return;
    if (g_StoryStarPending.size() != 0)
        return;
    if (Win3DFindByName("MissionObjectiveWindow") != nullptr)
        return;
    g_StoryStarPending.push_back(g_StoryStarLastObjective);
}

void StoryStarReset()
{
    // FUN_004b9bb0. Unless DAT_0066d35a, the pending list and the last-objective flag cleared.
    if (g_NNStoryStarKeepPending == 0)
    {
        g_StoryStarPending.clear();
        g_StoryStarHasLastObjective = 0;
    }
    // The banner unlinked and deleted with its subtree (FUN_0043d2a0 inline).
    if (g_MissionObjectiveWindow != nullptr)
    {
        CWin3D::Reparent(g_MissionObjectiveWindow, nullptr);
        CWin3D::DeleteTree(g_MissionObjectiveWindow);
    }
}

void StoryStarOnMissionMessage(FmtStr const* text, int type)
{
    // FUN_004b9c60 (cdecl).
    // Type 0xa prunes the history.
    if (type == 0xa)
    {
        StoryStarPruneHistory();
        return;
    }

    if (type != 0 && type != 1 && type != 2 && type != 3)
    {
        if (type == 5)
        {
            // A history entry, then the mission log opens (below).
            StoryStarAddHistory(text);
        }
        else
        {
            // OBJECTIVE queues, HISTORY records, OBJECTIVE_HISTORY does both; 4, 6 and the rest nothing.
            if (type == MISSION_MSG_OBJECTIVE || type == MISSION_MSG_OBJECTIVE_HISTORY)
                StoryStarPushPending(text);
            if (type == MISSION_MSG_HISTORY || type == MISSION_MSG_OBJECTIVE_HISTORY)
                StoryStarAddHistory(text);
            return;
        }
    }
    else
    {
        // The heading, by type.
        FmtStr heading;
        switch (type)
        {
        case 0:
            // The message's own template, ids 0x412 when it is 1.
            heading.BeginMadLib(text->m_MadLibID == 1 ? 0x412 : text->m_MadLibID);
            break;
        case 1:
            // Ids 0x4cf when it is 1.
            heading.BeginMadLib(text->m_MadLibID == 1 ? 0x4cf : text->m_MadLibID);
            break;
        case 2:
        case 3:
            // FUN_004b9bb0 inlined (the banner through FUN_0043d2a0 itself); 3 then begins ids
            // 0x4cf, 2 nothing.
            if (g_NNStoryStarKeepPending == 0)
            {
                g_StoryStarPending.clear();
                g_StoryStarHasLastObjective = 0;
            }
            if (g_MissionObjectiveWindow != nullptr)
            {
                CWin3D::Reparent(g_MissionObjectiveWindow, nullptr);
                CWin3D::DeleteTree(g_MissionObjectiveWindow);
            }
            if (type == 3)
                heading.BeginMadLib(0x4cf);
            break;
        }

        // With a heading, it is queued and recorded (the message itself is recorded first for 2
        // and 3); without one the message is queued and recorded.
        heading.EndMadLib();
        if (heading.m_MadLibID != 0)
        {
            StoryStarPushPending(&heading);
            if (type == 2 || type == 3)
                StoryStarAddHistory(text);
            StoryStarAddHistory(&heading);
        }
        else
        {
            StoryStarPushPending(text);
            StoryStarAddHistory(text);
        }
    }

    // Types 0 and 5 bring the mission log up.
    if (type != 0 && type != 5)
        return;
    if (!SinglePlayer() && Win3DAnyCaptured())
    {
        // A control holds the mouse in multiplayer: NN_MainButton opens it on its own later.
        g_NNMainButton->SetForceMissionLog(true); // FUN_0045dcc0(1)
        SetClientMouseCursorDrawFlag(1);           // FUN_0041dda0(1)
        return;
    }
    SetLetterboxTarget(0.0f, 3.0f); // FUN_0041a0f0
    SetClientMouseCursorDrawFlag(1);
    MouseSetCursor("Arrow", false); // FUN_0041dde0
    // An open story star goes, and NN_MainButton drops its panel.
    if (g_NNStoryStar != nullptr)
    {
        CWin3D::Reparent(g_NNStoryStar, nullptr);
        CWin3D::DeleteTree(g_NNStoryStar);
        g_NNMainButton->ResetPanel(); // FUN_0045cef0
    }
    g_NNMainButton->SetForceMissionLog(true);
    g_NNScreenUp = false;
    HUDPostCommand(USER_STORY_STAR, 0);
    g_NNScreenUp = true;
}

void StoryStarPushPending(FmtStr const* text)
{
    // FUN_004b9f90 (cdecl).
    // The 0x549c objective is only remembered.
    if (text->m_MadLibID == IDS_DEFERRED_OBJECTIVE)
    {
        g_StoryStarLastObjective = *text;
        g_StoryStarHasLastObjective = 1;
        return;
    }

    // Under the letterbox the queue starts over.
    if (IsLetterboxVisible())
    {
        while (g_StoryStarPending.begin() != g_StoryStarPending.end())
            g_StoryStarPending.erase(g_StoryStarPending.begin()); // FUN_004bd4b0
    }

    // The previous last entry.
    FmtStr const* previous = nullptr;
    if (g_StoryStarPending.size() != 0)
        previous = &g_StoryStarPending.back();

    // Append a copy, reveal its words, resolve its ids.
    g_StoryStarPending.push_back(*text);
    KnowledgeMapRevealFmtStr(text);
    FmtStr* const added = &g_StoryStarPending.back();
    StoryStarResolveIDs(added);

    // The same text twice in a row is dropped.
    if (previous == nullptr)
        return;
    FormatFmtStrMadLib(added, g_NNTextScratchB, g_NNTextScratchCapacity, true);
    FormatFmtStrMadLib(previous, g_NNTextScratchA, g_NNTextScratchCapacity, true);
    if (wcscmp(g_NNTextScratchB, g_NNTextScratchA) == 0)
        g_StoryStarPending.pop_back();
}

void StoryStarPruneHistory()
{
    // FUN_004ba0f0 (cdecl).
    // Single player: the server's copy is cleared first (type 0).
    if (SinglePlayer())
        StoryStarSendMissionLog(0, nullptr);

    // Every entry that is not a log line ('*') goes.
    std::list<FmtStr>::iterator it = g_StoryStarHistory.begin();
    while (it != g_StoryStarHistory.end())
    {
        FormatFmtStrMadLib(&*it, g_NNTextScratchB, g_NNTextScratchCapacity, true);
        if (g_NNTextScratchB[0] != L'*')
            it = g_StoryStarHistory.erase(it); // FUN_004bd620(0) + free
        else
            ++it;
    }

    // Single player: the rest re-sent oldest first (type 1). The formatted text is written
    // into the buffer before PackMissionLogData overwrites it.
    if (SinglePlayer() && !g_StoryStarHistory.empty())
    {
        std::list<FmtStr>::reverse_iterator back = g_StoryStarHistory.rbegin();
        for (; back != g_StoryStarHistory.rend(); ++back)
        {
            FmtStr const* const entry = &*back;
            FormatFmtStrMadLib(entry, g_NNTextScratchB, g_NNTextScratchCapacity, true);
            StoryStarSendMissionLog(1, entry);
        }
    }

    // The banner goes unless it shows the rank-up (retail's null test at 0x004ba229 is dead).
    if (g_MissionObjectiveWindow != nullptr && g_StoryStarPending.size() != 0 &&
        g_StoryStarPending.front().m_MadLibID != IDS_RANK_UP)
    {
        CWin3D::Reparent(g_MissionObjectiveWindow, nullptr);
        CWin3D::DeleteTree(g_MissionObjectiveWindow);
    }

    // The pending list emptied, whatever DAT_0066d35a.
    while (g_StoryStarPending.begin() != g_StoryStarPending.end())
        g_StoryStarPending.erase(g_StoryStarPending.begin()); // FUN_004bd4b0
}

void StoryStarAddHistory(FmtStr const* text)
{
    // FUN_004ba2a0 (cdecl).
    if (text == nullptr)
        return;

    // A deferred 0x549c entry at the front is replaced.
    if (g_StoryStarHistory.size() != 0 && g_StoryStarHistory.front().m_MadLibID == IDS_DEFERRED_OBJECTIVE)
        g_StoryStarHistory.erase(g_StoryStarHistory.begin()); // FUN_004bd4b0

    // The newest entry that is not a log line ('*').
    FmtStr const* newest = nullptr;
    if (g_StoryStarHistory.size() != 0)
    {
        for (std::list<FmtStr>::iterator it = g_StoryStarHistory.begin();
             it != g_StoryStarHistory.end(); ++it)
        {
            FormatFmtStrMadLib(&*it, g_NNTextScratchA, g_NNTextScratchCapacity, true);
            if (g_NNTextScratchA[0] != L'*')
            {
                newest = &*it;
                break;
            }
        }
    }

    // A copy in front, ids resolved.
    g_StoryStarHistory.push_front(*text);
    FmtStr* const added = &g_StoryStarHistory.front();
    StoryStarResolveIDs(added);

    // The same text as that entry is dropped again, unsent.
    if (newest != nullptr)
    {
        FormatFmtStrMadLib(added, g_NNTextScratchB, g_NNTextScratchCapacity, true);
        FormatFmtStrMadLib(newest, g_NNTextScratchA, g_NNTextScratchCapacity, true);
        if (wcscmp(g_NNTextScratchB, g_NNTextScratchA) == 0)
        {
            g_StoryStarHistory.pop_front();
            return;
        }
    }

    // Single player: the new entry goes to the server (type 1).
    if (SinglePlayer())
        StoryStarSendMissionLog(1, added);
}

void StoryStarLoadHistory(unsigned char* data, int size)
{
    // FUN_004ba430 (cdecl).
    while (g_StoryStarHistory.begin() != g_StoryStarHistory.end())
        g_StoryStarHistory.erase(g_StoryStarHistory.begin()); // FUN_004bd4b0

    // Unless DAT_0066d35a, the pending list too.
    if (g_NNStoryStarKeepPending == 0)
    {
        while (g_StoryStarPending.begin() != g_StoryStarPending.end())
            g_StoryStarPending.erase(g_StoryStarPending.begin());
        g_StoryStarHasLastObjective = 0;
    }

    // Retail reads the header and Count entries whatever the size (004ba4b3), so a count larger
    // than the entries in the block appends empty texts until memory runs out. The port loads
    // nothing from a block that does not hold its header and Count whole entries (Common's
    // reader walk, FmtStrFlatSize), tested before the first entry is appended.
    if (size < 8)
        return;

    // The count at +4 (signed), the records from +8.
    int remaining = size - 8;
    int count = reinterpret_cast<MissionLogDataHeader const*>(data)->count;
    unsigned char* cursor = data + 8;
    if (count <= 0)
        return;

    unsigned char const* walk = cursor;
    unsigned int left = (unsigned int)remaining;
    for (int entry = 0; entry < count; ++entry)
    {
        unsigned int const used = FmtStrFlatSize(walk, left);
        if (used == 0)
            return;
        walk += used;
        left -= used;
    }

    do
    {
        FmtStr record;
        ExtractMissionLogData(&record, cursor, remaining);
        g_StoryStarHistory.push_back(record);
        --count;
    } while (count != 0);
}

void StoryStarResolveIDs(FmtStr* text)
{
    // FUN_004ba5a0 (cdecl): by each value's TypeTag; everything else is left alone.
    for (FmtStr::Val* node = text->m_Head; node != nullptr; node = node->m_Next)
    {
        unsigned const id = node->value;
        switch (node->m_TypeTag)
        {
        case L'!':
            // A nested FmtStr, recursively.
            StoryStarResolveIDs(node->subtree);
            break;
        case L'S':
        {
            // The system's strid_name (ISystem slot 3), 0 without a system.
            Universe::ISystem const* const system = Universe::GetSystem(id);
            node->value = system == nullptr ? 0 : (unsigned)system->GetStridName();
            break;
        }
        case L'B':
        {
            // The base's strid_name (IBase slot 2), 0 without a base.
            Universe::IBase* const base = Universe::GetBase(id);
            node->value = base == nullptr ? 0 : (unsigned)base->m_StridName;
            break;
        }
        case L'G':
        {
            // The good's ids_name (+0x88), 0 without a good.
            CGoodInfo const* const good = GoodList::FindByID(id);
            node->value = good == nullptr ? 0 : (unsigned)good->m_IDsName;
            break;
        }
        case L'N':
            // A data block is freed and the node becomes an 'M' carrying its second dword.
            if (node->marker != nullptr)
            {
                unsigned const second = node->marker->field04;
                operator delete(node->marker);
                node->value = second;
                node->m_TypeTag = 0x4d;
            }
            break;
        case L'R':
        {
            // The reputation instance's first name's template, 0 when GetName fails.
            int const groupID = (int)id;
            FmtStr name1;
            FmtStr name2;
            wchar_t const* displayName; // not read
            int const found = Reputation::Vibe::GetName(groupID, name1, name2, displayName);
            node->value = found != 0 ? name1.m_MadLibID : 0;
            break;
        }
        case L'F':
        {
            // The faction's name ids; -1 becomes 0.
            unsigned const name = Reputation::GetName(id);
            node->value = name == 0xffffffff ? 0 : name;
            break;
        }
        case L'Z':
        {
            // The zone's name ids (IZone +0x84); an unknown zone keeps its id.
            Universe::IZone const* const zone = Universe::GetZone(id);
            if (zone != nullptr)
                node->value = (unsigned)zone->GetName();
            break;
        }
        default:
            break;
        }
    }
}

void StoryStarTick()
{
    // FUN_004bc990 (cdecl).
    // The arrival caption showing or a banner up: the idle time restarts.
    if ((g_NNArrivalText != nullptr && g_NNArrivalText->IsCaptionVisible()) ||
        g_MissionObjectiveWindow != nullptr)
    {
        g_StoryStarIdleTime = 0.0f;
        return;
    }

    // Nothing to show: the idle time runs.
    if (g_StoryStarPending.size() == 0 && g_StoryStarRankUp == 0)
    {
        g_StoryStarIdleTime =
            (float)(GetClientFrameTimeCapped() + (double)g_StoryStarIdleTime);
        return;
    }

    // Wait while a NeuroNet screen is up, the local server is held, a panel or a NavBar service
    // window is open, the cursor is hidden, or one of the four windows is showing.
    bool canShow = true;
    if (g_NNScreenUp || ShouldSkipLocalServerTick())
        canShow = false;
    if (NNMainButtonHasActivePanel())
        return;
    if (NavBarHasServiceWindow()) // FUN_00442720
        return;
    if (GetClientMouseCursorDrawFlag() == 0) // FUN_0041dd90
        return;
    if (!canShow)
        return;
    if (StoryStarMissionMessageUp())
        return;
    if (Win3DFindByName("NN_Trade") != nullptr)
        return;
    if (Win3DFindByName("NN_Scanner") != nullptr)
        return;
    if (Win3DFindByName("NN_CommodityByBase") != nullptr)
        return;

    // A pending rank-up goes to the FRONT of the queue as ids 0x3d3 with the rank, with the
    // rank-up sound (slot 0x27).
    if (g_StoryStarRankUp != 0)
    {
        FmtStr rankUp;
        rankUp.BeginMadLib(IDS_RANK_UP);
        rankUp.AppendInt((unsigned)g_StoryStarRankUp);
        rankUp.EndMadLib();
        g_StoryStarRankUp = 0;
        g_StoryStarPending.push_front(rankUp);
        StoryStarResolveIDs(&g_StoryStarPending.front());
        PlayOrRewindUISoundSlot(UI_SOUND_GAIN_LEVEL);
    }

    CWin3D* const window = WinFactoryCreate("MissionObjectiveWindow", "MissionObjectiveWindow",
                                           nullptr, nullptr);
    g_StoryStarIdleTime = 0.0f;
    if (window == nullptr)
        return;
    static_cast<CMissionObjectiveWindow*>(window)->ShowFrontObjective();
}

// ---------------------------------------------------------------------------------------------
// MissionObjectiveWindow

CMissionObjectiveWindow::CMissionObjectiveWindow()
    : m_Elapsed(0.0f)
    , m_Holding(0)
    , m_FadingIn(1)
    , m_Alpha(0xff)
    , m_HoldTime(2.5f)
    , m_Interrupted(0)
    , m_Text(nullptr)
{
    // Inlined into FUN_004bd170 (0x004bd1bc). Retail leaves +0x33c to Create; the port zeroes it.
    g_MissionObjectiveWindow = this;
}

CMissionObjectiveWindow::~CMissionObjectiveWindow()
{
    // FUN_004bb1e0: with nothing more pending the log icon flies into the mission-log button
    // (unless it already does).
    g_MissionObjectiveWindow = nullptr;
    if (g_StoryStarPending.size() == 0 && Win3DFindByName("MissionLogMoveToNNWindow") == nullptr)
    {
        WinFactoryCreate("MissionLogMoveToNNWindow", "MissionLogMoveToNNWindow", nullptr, nullptr);
    }
}

bool CMissionObjectiveWindow::Create(CWin3D* newParent, void* data)
{
    // FUN_004bb270 (RET 8).
    Vector const position = {NNFloatBits(0xbf041893), NNFloatBits(0x3e83126f), 0.0f};
    m_Text = CreateTextControl(
        "MissionObjectiveText", "MissionObjective", &position, nullptr, NNFloatBits(0x3f82f1aa),
        NNFloatBits(0x3cf5c28f), 2.0f, 0, 1, 0, 1);

    // No null test.
    FontString* const font = m_Text->GetFontString();
    if (font->m_MultiLine != 1)
    {
        font->m_MultiLine = 1;
        font->m_LayoutGen = 0;
    }

    // The banner sound, unless it announces a rank-up. The only maker (FUN_004bc990) creates
    // it with the pending list non-empty; retail's null test at 0x004bb2e3 is dead.
    if (g_StoryStarPending.front().m_MadLibID != IDS_RANK_UP)
        PlayOrRewindUISoundSlot(UI_SOUND_NEW_STORY_STAR);

    // After more than half a second idle the log icon flies back out of the button (unless it
    // already does).
    if (g_StoryStarIdleTime > 0.5f &&
        Win3DFindByName("MissionLogMoveFromNNWindow") == nullptr)
    {
        WinFactoryCreate("MissionLogMoveFromNNWindow", "MissionLogMoveFromNNWindow", nullptr,
                         nullptr);
    }

    SetOffset(0.0f, 0.0f, -1.0f);
    return CWin3D::Create(newParent, data);
}

void CMissionObjectiveWindow::Update()
{
    // LAB_004bb390.
    // With the HUD not picking (FUN_0045a740) or the local server held (FUN_0042d740) and no
    // mission message: a banner still fading in waits; otherwise it goes (its objective popped
    // unless it was interrupted).
    if ((HUDIsMousePickBlocked() || ShouldSkipLocalServerTick()) && !StoryStarMissionMessageUp())
    {
        if (m_FadingIn != 0)
            return;
        if (m_Interrupted == 0)
            g_StoryStarPending.pop_front();
        CWin3D::DeleteTree(this);
        return;
    }

    // Another NeuroNet window cuts a banner still in its first half short: straight to the
    // fade-out, the objective kept.
    if (NNMainButtonHasActivePanel() || NavBarHasServiceWindow() ||
        StoryStarMissionMessageUp() || Win3DFindByName("NN_Trade") != nullptr ||
        Win3DFindByName("NN_Scanner") != nullptr ||
        Win3DFindByName("NN_CommodityByBase") != nullptr)
    {
        if ((m_Holding != 0 || m_FadingIn != 0) && m_HoldTime * 0.5f > m_Elapsed)
        {
            m_FadingIn = 0;
            m_Holding = 0;
            m_Elapsed = 0.0f;
            m_Interrupted = 1;
        }
    }

    // The frame time, capped at 0.05f (compared as a double), doubled while fading in.
    double step = GetClientFrameTimeCapped();
    if (step > 0.05)
        step = (double)NNFloatBits(0x3d4ccccd); // DAT_005cb88c 0.05f
    if (m_FadingIn != 0)
        step = step + step;
    m_Elapsed = (float)(step + (double)m_Elapsed);

    // Holding until m_HoldTime is reached, then into the fade-out with the overshoot.
    if (m_Holding != 0)
    {
        if (m_Elapsed < m_HoldTime)
            return;
        m_Holding = 0;
        m_Elapsed = m_Elapsed - m_HoldTime;
    }

    // The alpha of DAT_00679bb0 (its top byte) scaled by the phase.
    unsigned long colour = g_NNPaletteCyan;
    unsigned char bytes[4];
    memcpy(bytes, &colour, sizeof(bytes));
    unsigned char const baseAlpha = bytes[3];
    unsigned char newAlpha;
    if (m_FadingIn != 0)
    {
        // Past 1.0 the fade-in ends (the overshoot kept, holding starts) at full alpha;
        // otherwise alpha * Elapsed, truncated.
        double scale = (double)m_Elapsed;
        if (m_Elapsed > 1.0f)
        {
            m_Elapsed = m_Elapsed - 1.0f;
            m_FadingIn = 0;
            m_Holding = 1;
            scale = 1.0;
        }
        newAlpha = (unsigned char)(int)((double)baseAlpha * scale);
    }
    else
    {
        // Past 1.0 the fade-out is over: the objective popped unless interrupted, and the
        // banner goes.
        if (m_Elapsed > 1.0f)
        {
            if (m_Interrupted == 0)
                g_StoryStarPending.pop_front();
            CWin3D::DeleteTree(this);
            return;
        }
        // alpha - (char)ftol(alpha * Elapsed).
        newAlpha = (unsigned char)(
            baseAlpha - (unsigned char)(int)((double)baseAlpha *
                                                                     (double)m_Elapsed));
    }

    bytes[3] = newAlpha;
    memcpy(&colour, bytes, sizeof(colour));
    m_Alpha = newAlpha;
    m_Text->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
}

void CMissionObjectiveWindow::Draw()
{
    // FUN_004bb680: with the HUD not picking or the local server held, drawn only under a
    // mission message.
    if ((HUDIsMousePickBlocked() || ShouldSkipLocalServerTick()) && !StoryStarMissionMessageUp())
        return;
    CWinControl::Draw();
}

void CMissionObjectiveWindow::ShowFrontObjective()
{
    // FUN_004bb6b0 (thiscall).
    if (g_StoryStarPending.size() == 0)
        return;

    // The front objective is remembered unless it is ids 0x762.
    FmtStr const* const front = &g_StoryStarPending.front();
    if (front->m_MadLibID != IDS_NO_LAST_OBJECTIVE)
    {
        g_StoryStarLastObjective = *front;
        g_StoryStarHasLastObjective = 1;
    }

    // Formatted without 'M' values, upper-cased (CharUpperW, FUN_005b74d9), and copied without
    // its new lines.
    FormatFmtStrMadLib(front, g_NNTextScratchA, g_NNTextScratchCapacity, false);
    CharUpperW(g_NNTextScratchA);
    int const length = (int)wcslen(g_NNTextScratchA);
    wchar_t* out = g_NNTextScratchB;
    for (int index = 0; index < length; ++index)
    {
        wchar_t const ch = g_NNTextScratchA[index];
        if (ch != L'\n')
        {
            *out = ch;
            ++out;
        }
    }
    *out = L'\0';

    m_Text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
}

// ---------------------------------------------------------------------------------------------
// NeuroNetStoryStar

CNNStoryStar::CNNStoryStar()
    : Field_0x32c(0)
    , m_CloseButton(nullptr)
    , m_HistoryText(nullptr)
    , m_HistoryShownCount(0)
    , m_LoadAutosaveButton(nullptr)
    , m_LoadSavegameButton(nullptr)
    , m_MainMenuButton(nullptr)
    , m_LoadAutosaveText(nullptr)
    , m_LoadSavegameText(nullptr)
    , m_MainMenuText(nullptr)
    , m_RespawnButton(nullptr)
    , m_NewPlayerButton(nullptr)
    , m_NewServerButton(nullptr)
    , m_RespawnText(nullptr)
    , m_NewPlayerText(nullptr)
    , m_NewServerText(nullptr)
    , m_MissionButton(nullptr)
    , m_MissionText(nullptr)
    , m_LogButton(nullptr)
    , m_LogText(nullptr)
    , m_MissionMode(1)
    , m_SavedCursorDrawFlag(0)
    , m_MissionScrollY(0)
    , m_LogScrollY(0)
    , m_PendingScrollY(-1)
    , m_PausedGame(0)
{
    // Inlined into FUN_004bd030 (0x004bd07c). Deviation: retail leaves the other control
    // pointers (and +0x32c, +0x37d, +0x380..+0x388) to Create, which writes only the layout's
    // own; SetProperty compares the clicked control against all of them, so the port zeroes
    // them.
    g_NNStoryStar = this;
}

CNNStoryStar::~CNNStoryStar()
{
    // FUN_004bb780: a game this window paused resumes (FUN_004a7690) and DAT_0067dcc8 drops.
    g_NNStoryStar = nullptr;
    g_NNKeepPanelOpen = 0;
    if (m_PausedGame != 0)
    {
        NNModalResumeGame(m_SavedCursorDrawFlag);
        m_PausedGame = 0;
        g_NNScreenUp = false;
    }
}

bool CNNStoryStar::Create(CWin3D* newParent, void* data)
{
    // FUN_004bb810 (RET 8).
    NavBarCloseService(true); // FUN_004424f0(1)
    SetMesh(g_StoryStarFrameMesh, 0);
    WinControlHalfExtentsFromMesh(&m_HalfExtents, &m_MeshHolder);

    // Normally the close button; when NN_MainButton forces the log (FUN_0045dcd0, no null test
    // on DAT_0066d3f0) the game pauses instead.
    if (!g_NNMainButton->GetForceMissionLog())
    {
        Vector const closePosition = {NNFloatBits(0x3ecf5c29), NNFloatBits(0x3e74bc6a), 0.0f};
        Vector const closeExtents = {NNFloatBits(0x3c9374bc), NNFloatBits(0x3c9374bc), 0.0f};
        m_CloseButton = CreateButtonControl("StoryStarCloseButton", g_StoryStarCloseMesh, nullptr,
                                          g_SelectSound, nullptr, &closePosition, nullptr,
                                          &closeExtents, 0, 0, 0, 0, IDS_TIP_CLOSE, 0, 0);
    }
    else
    {
        g_NNScreenUp = true;
        m_SavedCursorDrawFlag = NNModalPauseGame(); // FUN_004a7670
        m_PausedGame = 1;
    }

    bool const singlePlayer = SinglePlayer();
    Vector const titlePosition = {NNFloatBits(0xbed70a3d), NNFloatBits(0x3e808312), 0.0f};
    CreateTextControl("StoryStarTitle", "PageHeader", &titlePosition, nullptr,
                      NNFloatBits(0x3f59db23), NNFloatBits(0x3cf5c28f), 2.0f,
                      singlePlayer ? 0x610u : 0x62fu, 1, 0, 1);

    // The history text, shorter when the log is forced in multiplayer (room for three button
    // rows).
    float historyHeight = NNFloatBits(0x3ebc6a7f);
    if (g_NNMainButton->GetForceMissionLog() && !SinglePlayer())
        historyHeight = NNFloatBits(0x3e9e353f);
    Vector const historyOffset = {NNFloatBits(0xbec7ae14), NNFloatBits(0x3e4ccccd), 0.0f};
    m_HistoryText = CreateRichTextWin("StoryStarHistoryText", NNFloatBits(0x3f451eb8),
                                    historyHeight, &historyOffset, true);
    m_MissionScrollY = 0;
    m_LogScrollY = 0;
    m_PendingScrollY = -1;

    if (g_NNMainButton->GetForceMissionLog())
    {
        // The player died: DAT_0066d359 = 1 and the choice buttons.
        g_NNKeepPanelOpen = 1;
        Vector const extents = {NNFloatBits(0x3e083127), NNFloatBits(0x3cd4fdf4), 0.0f};
        if (SinglePlayer())
        {
            Vector const autosavePosition = {NNFloatBits(0xbe8e5604), NNFloatBits(0xbe570a3d), 0.0f};
            m_LoadAutosaveButton = CreateWireButtonControl("LoadAutosaveButton", g_SelectSound,
                                                         &autosavePosition, &extents, 0, 0, IDS_TIP_LOAD_THE_AUTOSAVE_GAME,
                                                         0, 0);
            Vector const savegamePosition = {NNFloatBits(0x3e8c49ba), NNFloatBits(0xbe570a3d), 0.0f};
            m_LoadSavegameButton = CreateWireButtonControl("LoadSavegameButton", g_SelectSound,
                                                         &savegamePosition, &extents, 0, 0, IDS_TIP_LOAD_PREVIOUSLY_SAVED_GAME,
                                                         0, 0);
        }
        Vector const mainMenuPosition = {NNFloatBits(0xba83126f), NNFloatBits(0xbe570a3d), 0.0f};
        m_MainMenuButton = CreateWireButtonControl("MainMenuButton", g_SelectSound, &mainMenuPosition,
                                                 &extents, 0, 0, IDS_TIP_GO_MAIN_MENU, 0, 0);
        if (!SinglePlayer())
        {
            Vector const respawnPosition = {NNFloatBits(0xbe8e5604), NNFloatBits(0xbe178d50), 0.0f};
            m_RespawnButton = CreateWireButtonControl("RespawnButtonButton", g_SelectSound,
                                                    &respawnPosition, &extents, 0, 0, IDS_TIP_RESPAWN_AT_PREVIOUS_BASE, 0, 0);
            Vector const newPlayerPosition = {NNFloatBits(0xba83126f), NNFloatBits(0xbe178d50), 0.0f};
            m_NewPlayerButton = CreateWireButtonControl("NewPlayerButtonButton", g_SelectSound,
                                                      &newPlayerPosition, &extents, 0, 0, IDS_TIP_SELECT_A_NEW_PLAYER, 0,
                                                      0);
            Vector const newServerPosition = {NNFloatBits(0x3e8c49ba), NNFloatBits(0xbe178d50), 0.0f};
            m_NewServerButton = CreateWireButtonControl("NewServerButtonButton", g_SelectSound,
                                                      &newServerPosition, &extents, 0, 0, IDS_TIP_SELECT_A_NEW_SERVER, 0,
                                                      0);
        }

        float const textWidth = NNFloatBits(0x3e8624dd);
        float const textHeight = NNFloatBits(0x3cf5c28f);
        float const textArg6 = NNFloatBits(0x3ff33333);
        if (SinglePlayer())
        {
            Vector const autosaveTextPosition = {NNFloatBits(0xbed16873), NNFloatBits(0xbe428f5c), 0.0f};
            m_LoadAutosaveText = CreateTextControl("LoadAutosaveText", g_ButtonTextStyle,
                                                 &autosaveTextPosition, nullptr, textWidth,
                                                 textHeight, textArg6, IDS_LOAD_AUTOSAVE, 1, 0, 1);
            Vector const savegameTextPosition = {NNFloatBits(0x3e126e98), NNFloatBits(0xbe428f5c), 0.0f};
            m_LoadSavegameText = CreateTextControl("LoadSavegameText", g_ButtonTextStyle,
                                                 &savegameTextPosition, nullptr, textWidth,
                                                 textHeight, textArg6, IDS_STORY_STAR_LOAD_GAME, 1, 0, 1);
        }
        Vector const mainMenuTextPosition = {NNFloatBits(0xbe051eb8), NNFloatBits(0xbe428f5c), 0.0f};
        m_MainMenuText = CreateTextControl("MainMenuText", g_ButtonTextStyle, &mainMenuTextPosition,
                                         nullptr, textWidth, textHeight, textArg6, IDS_MAIN_MENU, 1, 0, 1);
        if (!SinglePlayer())
        {
            Vector const respawnTextPosition = {NNFloatBits(0xbed16873), NNFloatBits(0xbe03126f), 0.0f};
            m_RespawnText = CreateTextControl("RespawnTextText", g_ButtonTextStyle,
                                            &respawnTextPosition, nullptr, textWidth, textHeight,
                                            textArg6, IDS_RESPAWN, 1, 0, 1);
            Vector const newPlayerTextPosition = {NNFloatBits(0xbe051eb8), NNFloatBits(0xbe03126f), 0.0f};
            m_NewPlayerText = CreateTextControl("NewPlayerTextText", g_ButtonTextStyle,
                                              &newPlayerTextPosition, nullptr, textWidth,
                                              textHeight, textArg6, IDS_NEW_PLAYER, 1, 0, 1);
            Vector const newServerTextPosition = {NNFloatBits(0x3e126e98), NNFloatBits(0xbe03126f), 0.0f};
            m_NewServerText = CreateTextControl("NewServerTextText", g_ButtonTextStyle,
                                              &newServerTextPosition, nullptr, textWidth,
                                              textHeight, textArg6, IDS_NEW_SERVER, 1, 0, 1);
        }
    }
    else if (SinglePlayer())
    {
        // Single player: the Mission / Log toggles.
        Vector const extents = {NNFloatBits(0x3e083127), NNFloatBits(0x3cd4fdf4), 0.0f};
        Vector const missionPosition = {NNFloatBits(0xbe4fdf3b), NNFloatBits(0xbe570a3d), 0.0f};
        m_MissionButton = CreateWireButtonControl("MissionButton", g_SelectSound, &missionPosition,
                                                &extents, 0, 0, IDS_TIP_VIEW_MISSION_INFORMATION, 0, 0);
        Vector const missionTextPosition = {NNFloatBits(0xbeab020c), NNFloatBits(0xbe408312), 0.0f};
        m_MissionText = CreateTextControl("MissionText", g_ButtonTextStyle, &missionTextPosition,
                                        nullptr, NNFloatBits(0x3e883127), NNFloatBits(0x3cf5c28f),
                                        2.0f, IDS_STORY_STAR_MISSION, 1, 0, 1);
        Vector const logPosition = {NNFloatBits(0x3e4dd2f2), NNFloatBits(0xbe570a3d), 0.0f};
        m_LogButton = CreateWireButtonControl("LogButton", g_SelectSound, &logPosition, &extents, 0, 0,
                                            IDS_TIP_VIEW_PERSONAL_LOG, 0, 0);
        Vector const logTextPosition = {NNFloatBits(0x3d8b4396), NNFloatBits(0xbe408312), 0.0f};
        m_LogText = CreateTextControl("LogText", g_ButtonTextStyle, &logTextPosition, nullptr,
                                    NNFloatBits(0x3e89374c), NNFloatBits(0x3cf5c28f), 2.0f, IDS_LOG,
                                    1, 0, 1);
    }

    // Single player with no best path and no forced log opens on the log; otherwise on the
    // objectives.
    bool mission = true;
    if (g_BestPaths.empty() && !g_NNMainButton->GetForceMissionLog() && SinglePlayer())
    {
        m_MissionMode = 0;
        mission = false;
    }
    SetMissionMode(mission);

    SetOffset(0.0f, 0.0f, 0.0f);
    HideAndDeactivate();
    return CWin3D::Create(newParent, data);
}

void CNNStoryStar::SetMissionMode(bool mission)
{
    // FUN_004bbfb0 (RET 4). The current page's scroll (FUN_00579970) is kept per page.
    int scrollX = 0;
    int scrollY = 0;
    m_HistoryText->GetScrollOrigin(&scrollX, &scrollY);
    if (m_MissionMode != 0)
        m_MissionScrollY = scrollY;
    else
        m_LogScrollY = scrollY;

    // The new page, and its scroll for the next Draw.
    m_MissionMode = (unsigned char)(mission ? 1 : 0);
    m_PendingScrollY = mission ? m_MissionScrollY : m_LogScrollY;

    // With both toggles, the chosen one highlighted (property 0xc).
    if (m_MissionButton != nullptr && m_LogButton != nullptr)
    {
        uintptr_t const on = mission ? 1u : 0u;
        uintptr_t const off = mission ? 0u : 1u;
        m_MissionButton->SetProperty(WIN_PROP_LIT, on, 0);
        m_MissionText->SetProperty(WIN_PROP_LIT, on, 0);
        m_LogButton->SetProperty(WIN_PROP_LIT, off, 0);
        m_LogText->SetProperty(WIN_PROP_LIT, off, 0);
    }

    RebuildHistoryText();
}

bool CNNStoryStar::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // LAB_004bc090 (RET 0xc). Neither message reaches WinControl's slot 23.
    (void)a;
    (void)b;
    if (msg == WIN_MSG_SHOW)
    {
        // Onto the parent's position, shown.
        if (m_Parent != nullptr)
            SetPosition(&m_Parent->GetPosition());
        ShowAndActivate();
        return true;
    }
    if (msg == WIN_MSG_HIDE)
    {
        // Unlinked and deleted with the subtree.
        CWin3D::Reparent(this, nullptr);
        CWin3D::DeleteTree(this);
        return true;
    }
    return false;
}

intptr_t CNNStoryStar::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_004bc110 (RET 0xc). Only 0x26 (a click, A = the control) is handled; everything else,
    // an unknown control included, returns 0 without reaching WinControl's slot 42.
    (void)b;
    if (msg != WIN_NOTIFY_CLICK)
        return 0;
    CWinControl* const clicked = reinterpret_cast<CWinControl*>(a);

    if (clicked == m_CloseButton)
    {
        // NN_MainButton's panel closes (FUN_0045a460), the NavBar collapses.
        NNMainButtonOnModalOpen();
        NavBarCloseService(true); // FUN_004424f0(1)
        return 1;
    }
    if (clicked == m_MissionButton)
    {
        SetMissionMode(true);
        return 1;
    }
    if (clicked == m_LogButton)
    {
        SetMissionMode(false);
        return 1;
    }
    if (clicked == m_LoadAutosaveButton)
    {
        NNMainButtonOnModalOpen();
        NavBarCloseService(true);
        LoadAutosave(); // FUN_004bc830
        return 1;
    }
    if (clicked == m_LoadSavegameButton)
    {
        NNMainButtonOnModalOpen();
        NavBarCloseService(true);
        OpenNNLoadSave(NN_LOAD_SAVE_MODE_STORY_STAR); // FUN_00488970(3)
        return 1;
    }
    if (clicked == m_MainMenuButton)
    {
        NNMainButtonOnModalOpen();
        NavBarCloseService(true);
        SetClientQuitRequested(true); // FUN_005b2c50: DAT_0067ecbd = 1
        return 1;
    }
    if (clicked == m_RespawnButton)
    {
        // DAT_0066d35a = 1, intro mode 4, USER_EXIT_GAME (0xc5).
        NNMainButtonOnModalOpen();
        NavBarCloseService(true);
        g_NNStoryStarKeepPending = 1;
        MenuNavSetIntroModeRequest(4); // FUN_00564b10(4)
        HUDPostCommand(USER_EXIT_GAME, 0);
        return 1;
    }
    if (clicked == m_NewPlayerButton)
    {
        NNMainButtonOnModalOpen();
        NavBarCloseService(true);
        MenuNavSetIntroModeRequest(2);
        HUDPostCommand(USER_EXIT_GAME, 0);
        return 1;
    }
    if (clicked != m_NewServerButton)
        return 0;

    // The server link goes first (FUN_005a8260).
    NNMainButtonOnModalOpen();
    NavBarCloseService(true);
    ShutdownServerConnection();
    MenuNavSetIntroModeRequest(3);
    HUDPostCommand(USER_EXIT_GAME, 0);
    return 1;
}

void CNNStoryStar::RebuildHistoryText()
{
    // FUN_004bc2a0 (thiscall).
    CRichTextWin* const target = m_HistoryText;
    target->ClearContent();
    RenderDisplayList rdl;
    {
        CStyleNode style(TEXT_STYLE_BODY);
        AppendNodeClone(rdl, style);
    }

    // The count shown is remembered; an empty history reads ids 0x40f.
    m_HistoryShownCount = (int)g_StoryStarHistory.size();
    if (g_StoryStarHistory.size() == 0)
    {
        LoadIDsIntoRdl(IDS_NO_MISSION_INFORMATION, rdl);
    }
    else
    {
        bool anyShown = false;       // [ESP+0xe]
        bool currentFound = false;   // [ESP+0xf]
        for (std::list<FmtStr>::iterator it = g_StoryStarHistory.begin();
             it != g_StoryStarHistory.end(); ++it)
        {
            // The entry formatted with 'M' values.
            FmtStr* const entry = &*it;
            FormatFmtStrMadLib(entry, g_NNTextScratchB, g_NNTextScratchCapacity, true);
            wchar_t const* text = g_NNTextScratchB;

            if (m_MissionMode != 0)
            {
                // Objectives only. The first one matching a waypoint of the current best path
                // is highlighted (StyleNode 0x3d0a), every other one plain (0x9ca4).
                if (g_NNTextScratchB[0] == L'*')
                    continue;
                bool match = false;
                if (!currentFound)
                {
                    int const waypointCount = BestPathGetWaypointCount(); // FUN_004c4fb0
                    for (int index = 0; index < waypointCount; ++index)
                    {
                        BestPathWaypoint* const waypoint = BestPathGetWaypoint(index); // FUN_004c4ff0
                        if (waypoint == nullptr)
                            continue;
                        // Both formatted without 'M' values into the two halves of
                        // DAT_0066dc60.
                        FmtStr marker(waypoint->m_Marker);
                        StoryStarResolveIDs(&marker);
                        int const half = g_NNTextScratchCapacity / 2;
                        FormatFmtStrMadLib(&marker, g_NNTextScratchA, half, false);
                        wchar_t* const second = g_NNTextScratchA + half;
                        FormatFmtStrMadLib(entry, second, half, false);
                        if (wcscmp(second, g_NNTextScratchA) == 0)
                        {
                            match = true;
                            break;
                        }
                    }
                }
                if (match)
                {
                    currentFound = true;
                    CStyleNode style(TEXT_STYLE_BODY_HIGHLIGHT);
                    AppendNodeClone(rdl, style);
                }
                else
                {
                    CStyleNode style(TEXT_STYLE_BODY);
                    AppendNodeClone(rdl, style);
                }
            }
            else
            {
                // Log lines only, without their '*'.
                if (g_NNTextScratchB[0] != L'*')
                    continue;
                text = g_NNTextScratchB + 1;
            }

            if (anyShown)
            {
                wcscpy(g_NNTextScratchA, L"\n"); // DAT_005d0a08
                AppendTextMaybeXMLRdl(g_NNTextScratchA,
                                      (unsigned)wcslen(g_NNTextScratchA), rdl, false);
            }

            // Ids 0x723 entries are highlighted and not prefixed.
            bool heading = false;
            if (entry->m_MadLibID == IDS_LOG_HEADING)
            {
                heading = true;
                CStyleNode style(TEXT_STYLE_BODY_HIGHLIGHT);
                AppendNodeClone(rdl, style);
            }

            // A text without ':' gets a prefix: objectives ids 0x626 (0x3db for the first one
            // while the log is forced), log lines ids 0x63c.
            if (wcschr(g_NNTextScratchB, L':') == nullptr && !heading)
            {
                unsigned prefix = 0x63c;
                if (m_MissionMode != 0)
                {
                    if (g_NNMainButton->GetForceMissionLog() && !anyShown)
                        prefix = 0x3db;
                    else
                        prefix = 0x626;
                }
                GetIDsStringWWithRawFallback(prefix, g_NNTextScratchA, g_NNTextScratchCapacity);
                wcscat(g_NNTextScratchA, text);
                AppendTextMaybeXMLRdl(g_NNTextScratchA,
                                      (unsigned)wcslen(g_NNTextScratchA), rdl, false);
            }
            else
            {
                AppendTextMaybeXMLRdl(text, (unsigned)wcslen(text), rdl, false);
            }
            anyShown = true;
        }
    }

    target->AppendContent(rdl);
}

void CNNStoryStar::LoadAutosave()
{
    // FUN_004bc830 (thiscall; `this` unused).
    if (!SinglePlayer())
    {
        // Multiplayer: intro mode 4 and USER_EXIT_GAME.
        MenuNavSetIntroModeRequest(4);
        HUDPostCommand(USER_EXIT_GAME, 0);
        return;
    }

    // The character list (FUN_005aa680 == 1), then the first record flagged as the auto-save
    // (+0x201).
    CharacterID charID;
    if (g_LoginMgr.RequestCharacterInfo() == 1)
    {
        int count = 0;
        MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
        while (g_LoginMgr.m_Characters.Traverse(node, true))
            count = count + 1;
        for (int index = 0; index < count; ++index)
        {
            CharacterSet::CharacterInfo* const info = g_LoginMgr.CharacterAt(index); // FUN_005aaca0
            if (info->isAutoSave != 0)
            {
                charID = info->id;
                break;
            }
        }
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_StoryStar.cpp",
              0x6d1, "Failed to retrieve available save games\n");
    }

    // Found: reload it.
    if (charID.m_Buffer[0] != 0)
    {
        QueueLoadGameCharacter(&charID, true);
        return;
    }
    // Not found: the load/save screen instead.
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_StoryStar.cpp",
          0x6db, "Failed to find character to reload\n");
    OpenNNLoadSave(NN_LOAD_SAVE_MODE_STORY_STAR);
}

void CNNStoryStar::Draw()
{
    // FUN_004bc940: WinControl's draw, then a pending scroll applied (FUN_005798b0(0, y)).
    CWinControl::Draw();
    if (m_PendingScrollY >= 0)
    {
        m_HistoryText->SetScrollOrigin(0, m_PendingScrollY);
        m_PendingScrollY = -1;
    }
}

void CNNStoryStar::Update()
{
    // FUN_004bc970: the base update, then a rebuild when the history changed size.
    CWin3D::Update();
    if (m_HistoryShownCount != (int)g_StoryStarHistory.size())
        RebuildHistoryText();
}

// ---------------------------------------------------------------------------------------------
// MissionLogMoveToNNWindow / MissionLogMoveFromNNWindow

CMissionLogMoveToNNWindow::CMissionLogMoveToNNWindow()
    : m_Icon(nullptr)
{
    // Inlined into FUN_004bd2c0 (0x004bd2fc). Retail leaves +0x34c to Create; the port zeroes it.
}

CMissionLogMoveToNNWindow::~CMissionLogMoveToNNWindow()
{
    // FUN_004bd510.
}

bool CMissionLogMoveToNNWindow::Create(CWin3D* newParent, void* data)
{
    // FUN_004bcd30 (RET 8).
    Vector const start = {0.0f, NNFloatBits(0x3e947ae1), NNFloatBits(0xbfa00000)};
    Vector const zero = {0.0f, 0.0f, 0.0f};
    m_Icon = CreateButtonControl("DummyMissionLog", g_StoryStarIconMesh, nullptr, nullptr, nullptr,
                               &start, nullptr, &zero, 0, 0, 0, 0, 0, 0, 0);

    // Over 0.3 s from the middle to the mission-log button.
    Vector const end = {NNFloatBits(0x3ed0e561), NNFloatBits(0x3eeb020c), NNFloatBits(0xbfa00000)};
    CButtonMover::Start(NNFloatBits(0x3e99999a));
    AddButton(m_Icon, &start, &end);

    SetOffset(0.0f, 0.0f, 0.0f);
    return CWin3D::Create(newParent, data);
}

void CMissionLogMoveToNNWindow::Update()
{
    // FUN_004bce50: once the slide is over (FUN_0055e280) the window deletes itself with its
    // subtree; otherwise the base update and the mover.
    if (!CButtonMover::IsActive())
    {
        CWin3D::DeleteTree(this);
        return;
    }
    CWin3D::Update();
    CButtonMover::Update();
}

CMissionLogMoveFromNNWindow::CMissionLogMoveFromNNWindow()
{
    // Inlined into FUN_004bd3f0 (0x004bd42c).
}

bool CMissionLogMoveFromNNWindow::Create(CWin3D* newParent, void* data)
{
    // FUN_004bceb0 (RET 8). The icon starts at the button.
    Vector const start = {NNFloatBits(0x3ed0e561), NNFloatBits(0x3eeb020c), NNFloatBits(0xbfa00000)};
    Vector const zero = {0.0f, 0.0f, 0.0f};
    m_Icon = CreateButtonControl("DummyMissionLog", g_StoryStarIconMesh, nullptr, nullptr, nullptr,
                               &start, nullptr, &zero, 0, 0, 0, 0, 0, 0, 0);

    // Over 0.2 s back to the middle.
    Vector const end = {0.0f, NNFloatBits(0x3e947ae1), NNFloatBits(0xbfa00000)};
    CButtonMover::Start(NNFloatBits(0x3e4ccccd));
    AddButton(m_Icon, &start, &end);

    SetOffset(0.0f, 0.0f, 0.0f);
    return CWin3D::Create(newParent, data);
}
