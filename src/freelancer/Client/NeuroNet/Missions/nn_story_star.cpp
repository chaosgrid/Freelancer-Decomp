// The mission log: the history and pending lists, the four windows with their factories and the
// server message handlers that feed them. See nn_story_star.h.
//
// Retail: freelancer.exe, Client\nn\NN_StoryStar.cpp (004b9890..004bd5d0).

#include "NeuroNet/Missions/nn_story_star.h"

#include "server_pub.h"                 // MissionMessageType

#include "NeuroNet/Missions/best_path.h"            // G_BestPaths (DAT_00672950), BestPathGetWaypoint(Count)
#include "Core/client_state.h"         // QueueLoadGameCharacter (FUN_005b2c70)
#include "Common/Fonts/font_string.h"          // FFontString (+0x28 LayoutGen, +0x30 bMultiLine)
#include "Core/globals.h"              // GetClientFrameTimeCapped (FUN_0042d680), ShouldSkipLocalServerTick
#include "Interface/event_handler.h" // HudPostCommand (FUN_005763b0)
#include "Space/HUD/hud_target.h"           // HudIsMousePickBlocked (FUN_0045a740)
#include "Common/Fonts/ids_rdl.h"              // RdlAppendNode, AppendTextMaybeXmlRdl, LoadIdsIntoRdl
#include "Common/Fonts/ids_strings.h"          // FormatFmtStrMadLib, GetIdsStringWWithRawFallback
#include "Common/mouse.h"        // Get/SetClientMouseCursorDrawFlag, MouseSetCursor
#include "NeuroNet/Missions/knowledge_map.h"        // KnowledgeMapRevealFmtStr (FUN_00459950)
#include "Network/login_mgr.h"            // G_LoginMgr (DAT_0067e7b8), G_Server (DAT_0067ecd0)
#include "Core/main_command_handler.h" // SetClientQuitRequested (FUN_005b2c50)
#include "Interface/Pages/intro_focus.h"     // MenuNavSetIntroModeRequest (FUN_00564b10)
#include "Interface/ui_sounds.h"         // PlayOrRewindUiSoundSlot (FUN_005645c0)
#include "GameFlow/nav_bar.h"              // NavBarCloseService (FUN_004424f0), NavBarHasServiceWindow (FUN_00442720)
#include "NeuroNet/nn_arrival_text.h"      // NnArrivalText::IsCaptionVisible (FUN_0045b2c0)
#include "NeuroNet/nn_load_save.h"         // OpenNnLoadSave (FUN_00488970)
#include "NeuroNet/nn_main_button.h"       // NN_MainButton, G_bNnKeepPanelOpen (DAT_0066d359)
#include "NeuroNet/nn_modal.h"             // G_NnMainButton, G_bNnScreenUp, NnFloatBits, ...
#include "NeuroNet/Controls/nn_text_control.h"
#include "NeuroNet/Controls/nn_text_scratch.h"      // G_NnTextScratchA / B (DAT_0066dc60 / DAT_0066fc60)
#include "NeuroNet/Controls/nn_ui_pulse.h"          // G_NnPaletteCyan
#include "Space/player_spawn.h"         // GetPlayerConnectionId (DAT_00673344)
#include "Interface/rich_text_win.h"
#include "Network/server_connect.h"       // ShutdownServerConnection (FUN_005a8260)
#include "Space/space_letterbox.h"      // SetLetterboxTarget (FUN_0041a0f0), IsLetterboxVisible
#include "Interface/win3d.h"
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"
#include "NeuroNet/Chat/chat_init.h"        // EChatTextStyle
#include "NeuroNet/Controls/nn_button_control.h"

#include "common_goods.h"         // GoodList::find_by_id
#include "common_reputation.h"    // Reputation::get_name, Reputation::Vibe::GetName
#include "server_pub.h"        // IServer::SetMissionLog (slot 76)
#include "common_misc.h"          // SinglePlayer
#include "common_universe.h"      // Universe::get_system / get_base / get_zone
#include "dacom.h"                // FDUMP
#include "string_ids.h"

#include <stdint.h>
#include <string.h>
#include <wchar.h>

// ---------------------------------------------------------------------------------------------
// The data model (static initializers LAB_004b9950 / LAB_004b9a00 / LAB_004b9ab0; the atexit
// bodies LAB_004b9990 / LAB_004b9a40 / LAB_004b9b10 are the lists' and the FmtStr's dtors).

std::list<FmtStr> G_StoryStarHistory;                    // DAT_00672330
std::list<FmtStr> G_StoryStarPending;                    // DAT_00672324
FmtStr G_StoryStarLastObjective;                         // DAT_0067230c
unsigned char G_bStoryStarHasLastObjective = 0;          // DAT_00672404
MissionObjectiveWindow* G_MissionObjectiveWindow = nullptr; // DAT_00672400
NeuroNetStoryStar* G_NeuroNetStoryStar = nullptr;        // DAT_006723fc
float G_StoryStarIdleTime = 0.0f;                        // DAT_00672408
int G_StoryStarRankUp = 0;                               // DAT_0067240c

// The four WINFACTORY statics (LAB_004b9890 / LAB_004b98c0 / LAB_004b98f0 / LAB_004b9920, each
// with its atexit thunk to FUN_00579380).
WINFACTORY<NeuroNetStoryStar> G_NeuroNetStoryStarFactory("NeuroNetStoryStar");       // DAT_006723c0
WINFACTORY<MissionObjectiveWindow> G_MissionObjectiveWindowFactory("MissionObjectiveWindow"); // DAT_00672394
WINFACTORY<MissionLogMoveToNNWindow> G_MissionLogMoveToNNWindowFactory("MissionLogMoveToNNWindow"); // DAT_00672368
WINFACTORY<MissionLogMoveFromNNWindow> G_MissionLogMoveFromNNWindowFactory("MissionLogMoveFromNNWindow"); // DAT_0067233c

namespace
{
    char const kStoryStarFrameMesh[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp"; // 005ce994
    char const kStoryStarCloseMesh[] = "Interface\\NeuroNet\\Inventory\\x.3db";              // 005d01d0
    char const kStoryStarIconMesh[] = "interface\\NeuroNet\\icons\\NN_storystar.3db";        // 005cec64
    char const kSelectSound[] = "ui_select_item";                                           // 005ced30
    char const kButtonTextStyle[] = "ButtonText";                                           // 005d0410

    // The mad-lib ids the data model tests.
    unsigned const kIdsDeferredObjective = 0x549c; // kept aside, never queued (FUN_004b9f90)
    unsigned const kIdsRankUp = 0x3d3;             // the rank-up banner (FUN_004bc990)
    unsigned const kIdsNoLastObjective = 0x762;    // not remembered by FUN_004bb6b0
    unsigned const kIdsLogHeading = 0x723;         // highlighted without a prefix (FUN_004bc2a0)

    // The first of the windows the banner and the driver yield to (0x004bb3ae, 0x004bb46c,
    // 0x004bca4a): the mission message, the trade window, the scanner and the commodity list.
    bool StoryStarMissionMessageUp()
    {
        return Win3DFindByName("NeuroNetMissionMessage") != nullptr;
    }

    // The clone-into-list idiom: the insert clones the clone again and the first is deleted.
    void AppendNodeClone(RenderDisplayList& List, RDLNode const& Node)
    {
        RDLNode* const Temp = Node.Clone();
        RdlAppendNode(List, Temp->Clone());
        delete Temp;
    }

    // IServer slot 76 SetMissionLog -- the three single-player sends (0x004ba118, 0x004ba1e1,
    // 0x004ba407).
    void StoryStarSendMissionLog(int Type, FmtStr const* Text)
    {
        int const Size = PackMissionLogData(Type, Text,
                                            reinterpret_cast<unsigned char*>(G_NnTextScratchB),
                                            G_NnTextScratchCapacity * 2);
        G_Server->SetMissionLog(GetPlayerConnectionId(),
                                reinterpret_cast<unsigned char*>(G_NnTextScratchB), Size);
    }
}

// ---------------------------------------------------------------------------------------------
// The cdecl data-model functions.

void StoryStarSetRankUp(int Rank)
{
    // FUN_004b9b20
    G_StoryStarRankUp = Rank;
}

void StoryStarForgetLastObjective()
{
    // FUN_004b9b30
    G_bStoryStarHasLastObjective = 0;
}

void StoryStarRequeueLastObjective()
{
    // FUN_004b9b40: a remembered objective, nothing pending and no banner -> a copy of it at
    // the back of the pending list.
    if (G_bStoryStarHasLastObjective == 0)
        return;
    if (G_StoryStarPending.size() != 0)
        return;
    if (Win3DFindByName("MissionObjectiveWindow") != nullptr)
        return;
    G_StoryStarPending.push_back(G_StoryStarLastObjective);
}

void StoryStarReset()
{
    // FUN_004b9bb0. Unless DAT_0066d35a, the pending list and the last-objective flag cleared.
    if (G_bNnStoryStarKeepPending == 0)
    {
        G_StoryStarPending.clear();
        G_bStoryStarHasLastObjective = 0;
    }
    // The banner unlinked and deleted with its subtree (FUN_0043d2a0 inline).
    if (G_MissionObjectiveWindow != nullptr)
    {
        Win3DReparent(G_MissionObjectiveWindow, nullptr);
        Win3DDeleteTree(G_MissionObjectiveWindow);
    }
}

void StoryStarOnMissionMessage(FmtStr const* Text, int Type)
{
    // FUN_004b9c60 (cdecl).
    // Type 0xa prunes the history.
    if (Type == 0xa)
    {
        StoryStarPruneHistory();
        return;
    }

    if (Type != 0 && Type != 1 && Type != 2 && Type != 3)
    {
        if (Type == 5)
        {
            // A history entry, then the mission log opens (below).
            StoryStarAddHistory(Text);
        }
        else
        {
            // OBJECTIVE queues, HISTORY records, OBJECTIVE_HISTORY does both; 4, 6 and the rest nothing.
            if (Type == MISSION_MSG_OBJECTIVE || Type == MISSION_MSG_OBJECTIVE_HISTORY)
                StoryStarPushPending(Text);
            if (Type == MISSION_MSG_HISTORY || Type == MISSION_MSG_OBJECTIVE_HISTORY)
                StoryStarAddHistory(Text);
            return;
        }
    }
    else
    {
        // The heading, by type.
        FmtStr Heading;
        switch (Type)
        {
        case 0:
            // The message's own template, ids 0x412 when it is 1.
            Heading.begin_mad_lib(Text->MadLibId == 1 ? 0x412 : Text->MadLibId);
            break;
        case 1:
            // Ids 0x4cf when it is 1.
            Heading.begin_mad_lib(Text->MadLibId == 1 ? 0x4cf : Text->MadLibId);
            break;
        case 2:
        case 3:
            // FUN_004b9bb0 inlined (the banner through FUN_0043d2a0 itself); 3 then begins ids
            // 0x4cf, 2 nothing.
            if (G_bNnStoryStarKeepPending == 0)
            {
                G_StoryStarPending.clear();
                G_bStoryStarHasLastObjective = 0;
            }
            if (G_MissionObjectiveWindow != nullptr)
            {
                Win3DReparent(G_MissionObjectiveWindow, nullptr);
                Win3DDeleteTree(G_MissionObjectiveWindow);
            }
            if (Type == 3)
                Heading.begin_mad_lib(0x4cf);
            break;
        }

        // With a heading, it is queued and recorded (the message itself is recorded first for 2
        // and 3); without one the message is queued and recorded.
        Heading.end_mad_lib();
        if (Heading.MadLibId != 0)
        {
            StoryStarPushPending(&Heading);
            if (Type == 2 || Type == 3)
                StoryStarAddHistory(Text);
            StoryStarAddHistory(&Heading);
        }
        else
        {
            StoryStarPushPending(Text);
            StoryStarAddHistory(Text);
        }
    }

    // Types 0 and 5 bring the mission log up.
    if (Type != 0 && Type != 5)
        return;
    if (!SinglePlayer() && Win3DAnyCaptured())
    {
        // A control holds the mouse in multiplayer: NN_MainButton opens it on its own later.
        G_NnMainButton->SetForceMissionLog(true); // FUN_0045dcc0(1)
        SetClientMouseCursorDrawFlag(1);           // FUN_0041dda0(1)
        return;
    }
    SetLetterboxTarget(0.0f, 3.0f); // FUN_0041a0f0
    SetClientMouseCursorDrawFlag(1);
    MouseSetCursor("Arrow", false); // FUN_0041dde0
    // An open story star goes, and NN_MainButton drops its panel.
    if (G_NeuroNetStoryStar != nullptr)
    {
        Win3DReparent(G_NeuroNetStoryStar, nullptr);
        Win3DDeleteTree(G_NeuroNetStoryStar);
        G_NnMainButton->ResetPanel(); // FUN_0045cef0
    }
    G_NnMainButton->SetForceMissionLog(true);
    G_bNnScreenUp = false;
    HudPostCommand(USER_STORY_STAR, 0);
    G_bNnScreenUp = true;
}

void StoryStarPushPending(FmtStr const* Text)
{
    // FUN_004b9f90 (cdecl).
    // The 0x549c objective is only remembered.
    if (Text->MadLibId == kIdsDeferredObjective)
    {
        G_StoryStarLastObjective = *Text;
        G_bStoryStarHasLastObjective = 1;
        return;
    }

    // Under the letterbox the queue starts over.
    if (IsLetterboxVisible())
    {
        while (G_StoryStarPending.begin() != G_StoryStarPending.end())
            G_StoryStarPending.erase(G_StoryStarPending.begin()); // FUN_004bd4b0
    }

    // The previous last entry.
    FmtStr const* Previous = nullptr;
    if (G_StoryStarPending.size() != 0)
        Previous = &G_StoryStarPending.back();

    // Append a copy, reveal its words, resolve its ids.
    G_StoryStarPending.push_back(*Text);
    KnowledgeMapRevealFmtStr(Text);
    FmtStr* const Added = &G_StoryStarPending.back();
    StoryStarResolveIds(Added);

    // The same text twice in a row is dropped.
    if (Previous == nullptr)
        return;
    FormatFmtStrMadLib(Added, G_NnTextScratchB, G_NnTextScratchCapacity, true);
    FormatFmtStrMadLib(Previous, G_NnTextScratchA, G_NnTextScratchCapacity, true);
    if (wcscmp(G_NnTextScratchB, G_NnTextScratchA) == 0)
        G_StoryStarPending.pop_back();
}

void StoryStarPruneHistory()
{
    // FUN_004ba0f0 (cdecl).
    // Single player: the server's copy is cleared first (type 0).
    if (SinglePlayer())
        StoryStarSendMissionLog(0, nullptr);

    // Every entry that is not a log line ('*') goes.
    std::list<FmtStr>::iterator It = G_StoryStarHistory.begin();
    while (It != G_StoryStarHistory.end())
    {
        FormatFmtStrMadLib(&*It, G_NnTextScratchB, G_NnTextScratchCapacity, true);
        if (G_NnTextScratchB[0] != L'*')
            It = G_StoryStarHistory.erase(It); // FUN_004bd620(0) + free
        else
            ++It;
    }

    // Single player: the rest re-sent oldest first (type 1). The formatted text is written
    // into the buffer before PackMissionLogData overwrites it.
    if (SinglePlayer() && !G_StoryStarHistory.empty())
    {
        std::list<FmtStr>::reverse_iterator Back = G_StoryStarHistory.rbegin();
        for (; Back != G_StoryStarHistory.rend(); ++Back)
        {
            FmtStr const* const Entry = &*Back;
            FormatFmtStrMadLib(Entry, G_NnTextScratchB, G_NnTextScratchCapacity, true);
            StoryStarSendMissionLog(1, Entry);
        }
    }

    // The banner goes unless it shows the rank-up (retail's null test at 0x004ba229 is dead).
    if (G_MissionObjectiveWindow != nullptr && G_StoryStarPending.size() != 0 &&
        G_StoryStarPending.front().MadLibId != kIdsRankUp)
    {
        Win3DReparent(G_MissionObjectiveWindow, nullptr);
        Win3DDeleteTree(G_MissionObjectiveWindow);
    }

    // The pending list emptied, whatever DAT_0066d35a.
    while (G_StoryStarPending.begin() != G_StoryStarPending.end())
        G_StoryStarPending.erase(G_StoryStarPending.begin()); // FUN_004bd4b0
}

void StoryStarAddHistory(FmtStr const* Text)
{
    // FUN_004ba2a0 (cdecl).
    if (Text == nullptr)
        return;

    // A deferred 0x549c entry at the front is replaced.
    if (G_StoryStarHistory.size() != 0 && G_StoryStarHistory.front().MadLibId == kIdsDeferredObjective)
        G_StoryStarHistory.erase(G_StoryStarHistory.begin()); // FUN_004bd4b0

    // The newest entry that is not a log line ('*').
    FmtStr const* Newest = nullptr;
    if (G_StoryStarHistory.size() != 0)
    {
        for (std::list<FmtStr>::iterator It = G_StoryStarHistory.begin();
             It != G_StoryStarHistory.end(); ++It)
        {
            FormatFmtStrMadLib(&*It, G_NnTextScratchA, G_NnTextScratchCapacity, true);
            if (G_NnTextScratchA[0] != L'*')
            {
                Newest = &*It;
                break;
            }
        }
    }

    // A copy in front, ids resolved.
    G_StoryStarHistory.push_front(*Text);
    FmtStr* const Added = &G_StoryStarHistory.front();
    StoryStarResolveIds(Added);

    // The same text as that entry is dropped again, unsent.
    if (Newest != nullptr)
    {
        FormatFmtStrMadLib(Added, G_NnTextScratchB, G_NnTextScratchCapacity, true);
        FormatFmtStrMadLib(Newest, G_NnTextScratchA, G_NnTextScratchCapacity, true);
        if (wcscmp(G_NnTextScratchB, G_NnTextScratchA) == 0)
        {
            G_StoryStarHistory.pop_front();
            return;
        }
    }

    // Single player: the new entry goes to the server (type 1).
    if (SinglePlayer())
        StoryStarSendMissionLog(1, Added);
}

void StoryStarLoadHistory(unsigned char* Data, int Size)
{
    // FUN_004ba430 (cdecl).
    while (G_StoryStarHistory.begin() != G_StoryStarHistory.end())
        G_StoryStarHistory.erase(G_StoryStarHistory.begin()); // FUN_004bd4b0

    // Unless DAT_0066d35a, the pending list too.
    if (G_bNnStoryStarKeepPending == 0)
    {
        while (G_StoryStarPending.begin() != G_StoryStarPending.end())
            G_StoryStarPending.erase(G_StoryStarPending.begin());
        G_bStoryStarHasLastObjective = 0;
    }

    // Retail reads the header and Count entries whatever the size (004ba4b3), so a count larger
    // than the entries in the block appends empty texts until memory runs out. The port loads
    // nothing from a block that does not hold its header and Count whole entries (Common's
    // reader walk, FmtStrFlatSize), tested before the first entry is appended.
    if (Size < 8)
        return;

    // The count at +4 (signed), the records from +8.
    int Remaining = Size - 8;
    int Count = reinterpret_cast<FMissionLogDataHeader const*>(Data)->Count;
    unsigned char* Cursor = Data + 8;
    if (Count <= 0)
        return;

    unsigned char const* Walk = Cursor;
    unsigned int Left = static_cast<unsigned int>(Remaining);
    for (int Entry = 0; Entry < Count; ++Entry)
    {
        unsigned int const Used = FmtStrFlatSize(Walk, Left);
        if (Used == 0)
            return;
        Walk += Used;
        Left -= Used;
    }

    do
    {
        FmtStr Record;
        ExtractMissionLogData(&Record, Cursor, Remaining);
        G_StoryStarHistory.push_back(Record);
        --Count;
    } while (Count != 0);
}

void StoryStarResolveIds(FmtStr* Text)
{
    // FUN_004ba5a0 (cdecl): by each value's TypeTag; everything else is left alone.
    for (FmtStr::Val* Node = Text->Head; Node != nullptr; Node = Node->Next)
    {
        unsigned const Id = Node->Value;
        switch (Node->TypeTag)
        {
        case L'!':
            // A nested FmtStr, recursively.
            StoryStarResolveIds(Node->Subtree);
            break;
        case L'S':
        {
            // The system's strid_name (ISystem slot 3), 0 without a system.
            Universe::ISystem const* const System = Universe::get_system(Id);
            Node->Value = System == nullptr ? 0 : (unsigned)System->GetStridName();
            break;
        }
        case L'B':
        {
            // The base's strid_name (IBase slot 2), 0 without a base.
            Universe::IBase* const Base = Universe::get_base(Id);
            Node->Value = Base == nullptr ? 0 : (unsigned)Base->StridName;
            break;
        }
        case L'G':
        {
            // The good's ids_name (+0x88), 0 without a good.
            GoodInfo const* const Good = GoodList::find_by_id(Id);
            Node->Value = Good == nullptr ? 0 : (unsigned)Good->IdsName;
            break;
        }
        case L'N':
            // A data block is freed and the node becomes an 'M' carrying its second dword.
            if (Node->Marker != nullptr)
            {
                unsigned const Second = Node->Marker->Data[1];
                operator delete(Node->Marker);
                Node->Value = Second;
                Node->TypeTag = 0x4d;
            }
            break;
        case L'R':
        {
            // The reputation instance's first name's template, 0 when GetName fails.
            int const GroupId = static_cast<int>(Id);
            FmtStr Name1;
            FmtStr Name2;
            wchar_t const* DisplayName; // not read
            int const bFound = Reputation::Vibe::GetName(GroupId, Name1, Name2, DisplayName);
            Node->Value = bFound != 0 ? Name1.MadLibId : 0u;
            break;
        }
        case L'F':
        {
            // The faction's name ids; -1 becomes 0.
            unsigned const Name = Reputation::get_name(Id);
            Node->Value = Name == 0xffffffffu ? 0u : Name;
            break;
        }
        case L'Z':
        {
            // The zone's name ids (IZone +0x84); an unknown zone keeps its id.
            Universe::IZone const* const Zone = Universe::get_zone(Id);
            if (Zone != nullptr)
                Node->Value = (unsigned)Zone->GetName();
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
    if ((G_NnArrivalText != nullptr && G_NnArrivalText->IsCaptionVisible()) ||
        G_MissionObjectiveWindow != nullptr)
    {
        G_StoryStarIdleTime = 0.0f;
        return;
    }

    // Nothing to show: the idle time runs.
    if (G_StoryStarPending.size() == 0 && G_StoryStarRankUp == 0)
    {
        G_StoryStarIdleTime =
            static_cast<float>(GetClientFrameTimeCapped() + static_cast<double>(G_StoryStarIdleTime));
        return;
    }

    // Wait while a NeuroNet screen is up, the local server is held, a panel or a NavBar service
    // window is open, the cursor is hidden, or one of the four windows is showing.
    bool bCanShow = true;
    if (G_bNnScreenUp || ShouldSkipLocalServerTick())
        bCanShow = false;
    if (NnMainButtonHasActivePanel())
        return;
    if (NavBarHasServiceWindow()) // FUN_00442720
        return;
    if (GetClientMouseCursorDrawFlag() == 0) // FUN_0041dd90
        return;
    if (!bCanShow)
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
    if (G_StoryStarRankUp != 0)
    {
        FmtStr RankUp;
        RankUp.begin_mad_lib(kIdsRankUp);
        RankUp.append_int(static_cast<unsigned>(G_StoryStarRankUp));
        RankUp.end_mad_lib();
        G_StoryStarRankUp = 0;
        G_StoryStarPending.push_front(RankUp);
        StoryStarResolveIds(&G_StoryStarPending.front());
        PlayOrRewindUiSoundSlot(kUiSoundGainLevel);
    }

    Win3D* const Window = WinFactoryCreate("MissionObjectiveWindow", "MissionObjectiveWindow",
                                           nullptr, nullptr);
    G_StoryStarIdleTime = 0.0f;
    if (Window == nullptr)
        return;
    static_cast<MissionObjectiveWindow*>(Window)->ShowFrontObjective();
}

// ---------------------------------------------------------------------------------------------
// MissionObjectiveWindow

MissionObjectiveWindow::MissionObjectiveWindow()
    : Elapsed(0.0f)
    , bHolding(0)
    , bFadingIn(1)
    , Alpha(0xff)
    , Pad333(0)
    , HoldTime(2.5f)
    , bInterrupted(0)
    , Text(nullptr)
{
    // Inlined into FUN_004bd170 (0x004bd1bc). Retail leaves +0x33c to Create; the port zeroes it.
    Pad339[0] = 0;
    Pad339[1] = 0;
    Pad339[2] = 0;
    G_MissionObjectiveWindow = this;
}

MissionObjectiveWindow::~MissionObjectiveWindow()
{
    // FUN_004bb1e0: with nothing more pending the log icon flies into the mission-log button
    // (unless it already does).
    G_MissionObjectiveWindow = nullptr;
    if (G_StoryStarPending.size() == 0 && Win3DFindByName("MissionLogMoveToNNWindow") == nullptr)
    {
        WinFactoryCreate("MissionLogMoveToNNWindow", "MissionLogMoveToNNWindow", nullptr, nullptr);
    }
}

bool MissionObjectiveWindow::Create(Win3D* NewParent, void* Data)
{
    // FUN_004bb270 (RET 8).
    Vector const Position = {NnFloatBits(0xbf041893), NnFloatBits(0x3e83126f), 0.0f};
    Text = CreateTextControl(
        "MissionObjectiveText", "MissionObjective", &Position, nullptr, NnFloatBits(0x3f82f1aa),
        NnFloatBits(0x3cf5c28f), 2.0f, 0, 1, 0, 1);

    // No null test.
    FFontString* const Font = Text->GetFontString();
    if (Font->bMultiLine != 1)
    {
        Font->bMultiLine = 1;
        Font->LayoutGen = 0;
    }

    // The banner sound, unless it announces a rank-up. The only maker (FUN_004bc990) creates
    // it with the pending list non-empty; retail's null test at 0x004bb2e3 is dead.
    if (G_StoryStarPending.front().MadLibId != kIdsRankUp)
        PlayOrRewindUiSoundSlot(kUiSoundNewStoryStar);

    // After more than half a second idle the log icon flies back out of the button (unless it
    // already does).
    if (G_StoryStarIdleTime > 0.5f &&
        Win3DFindByName("MissionLogMoveFromNNWindow") == nullptr)
    {
        WinFactoryCreate("MissionLogMoveFromNNWindow", "MissionLogMoveFromNNWindow", nullptr,
                         nullptr);
    }

    SetOffset(0.0f, 0.0f, -1.0f);
    return Win3D::Create(NewParent, Data);
}

void MissionObjectiveWindow::Update()
{
    // LAB_004bb390.
    // With the HUD not picking (FUN_0045a740) or the local server held (FUN_0042d740) and no
    // mission message: a banner still fading in waits; otherwise it goes (its objective popped
    // unless it was interrupted).
    if (HudIsMousePickBlocked() || ShouldSkipLocalServerTick())
    {
        if (!StoryStarMissionMessageUp())
        {
            if (bFadingIn != 0)
                return;
            if (bInterrupted == 0)
                G_StoryStarPending.pop_front();
            Win3DDeleteTree(this);
            return;
        }
    }

    // Another NeuroNet window cuts a banner still in its first half short: straight to the
    // fade-out, the objective kept.
    if (NnMainButtonHasActivePanel() || NavBarHasServiceWindow() ||
        StoryStarMissionMessageUp() || Win3DFindByName("NN_Trade") != nullptr ||
        Win3DFindByName("NN_Scanner") != nullptr ||
        Win3DFindByName("NN_CommodityByBase") != nullptr)
    {
        if ((bHolding != 0 || bFadingIn != 0) && HoldTime * 0.5f > Elapsed)
        {
            bFadingIn = 0;
            bHolding = 0;
            Elapsed = 0.0f;
            bInterrupted = 1;
        }
    }

    // The frame time, capped at 0.05f (compared as a double), doubled while fading in.
    double Step = GetClientFrameTimeCapped();
    if (Step > 0.05)
        Step = static_cast<double>(NnFloatBits(0x3d4ccccd)); // DAT_005cb88c 0.05f
    if (bFadingIn != 0)
        Step = Step + Step;
    Elapsed = static_cast<float>(Step + static_cast<double>(Elapsed));

    // Holding until HoldTime is reached, then into the fade-out with the overshoot.
    if (bHolding != 0)
    {
        if (Elapsed < HoldTime)
            return;
        bHolding = 0;
        Elapsed = Elapsed - HoldTime;
    }

    // The alpha of DAT_00679bb0 (its top byte) scaled by the phase.
    unsigned long Colour = G_NnPaletteCyan;
    unsigned char Bytes[4];
    memcpy(Bytes, &Colour, sizeof(Bytes));
    unsigned char const BaseAlpha = Bytes[3];
    unsigned char NewAlpha;
    if (bFadingIn != 0)
    {
        // Past 1.0 the fade-in ends (the overshoot kept, holding starts) at full alpha;
        // otherwise alpha * Elapsed, truncated.
        double Scale = static_cast<double>(Elapsed);
        if (Elapsed > 1.0f)
        {
            Elapsed = Elapsed - 1.0f;
            bFadingIn = 0;
            bHolding = 1;
            Scale = 1.0;
        }
        NewAlpha = static_cast<unsigned char>(static_cast<int>(static_cast<double>(BaseAlpha) * Scale));
    }
    else
    {
        // Past 1.0 the fade-out is over: the objective popped unless interrupted, and the
        // banner goes.
        if (Elapsed > 1.0f)
        {
            if (bInterrupted == 0)
                G_StoryStarPending.pop_front();
            Win3DDeleteTree(this);
            return;
        }
        // alpha - (char)ftol(alpha * Elapsed).
        NewAlpha = static_cast<unsigned char>(
            BaseAlpha - static_cast<unsigned char>(static_cast<int>(static_cast<double>(BaseAlpha) *
                                                                     static_cast<double>(Elapsed))));
    }

    Bytes[3] = NewAlpha;
    memcpy(&Colour, Bytes, sizeof(Colour));
    Alpha = NewAlpha;
    Text->SetProperty(kWinPropColour, reinterpret_cast<uintptr_t>(&Colour), 1);
}

void MissionObjectiveWindow::Draw()
{
    // FUN_004bb680: with the HUD not picking or the local server held, drawn only under a
    // mission message.
    if ((HudIsMousePickBlocked() || ShouldSkipLocalServerTick()) && !StoryStarMissionMessageUp())
        return;
    WinControl::Draw();
}

void MissionObjectiveWindow::ShowFrontObjective()
{
    // FUN_004bb6b0 (thiscall).
    if (G_StoryStarPending.size() == 0)
        return;

    // The front objective is remembered unless it is ids 0x762.
    FmtStr const* const Front = &G_StoryStarPending.front();
    if (Front->MadLibId != kIdsNoLastObjective)
    {
        G_StoryStarLastObjective = *Front;
        G_bStoryStarHasLastObjective = 1;
    }

    // Formatted without 'M' values, upper-cased (CharUpperW, FUN_005b74d9), and copied without
    // its new lines.
    FormatFmtStrMadLib(Front, G_NnTextScratchA, G_NnTextScratchCapacity, false);
    CharUpperW(G_NnTextScratchA);
    int const Length = static_cast<int>(wcslen(G_NnTextScratchA));
    wchar_t* Out = G_NnTextScratchB;
    for (int Index = 0; Index < Length; ++Index)
    {
        wchar_t const Ch = G_NnTextScratchA[Index];
        if (Ch != L'\n')
        {
            *Out = Ch;
            ++Out;
        }
    }
    *Out = L'\0';

    Text->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(G_NnTextScratchB), 0);
}

// ---------------------------------------------------------------------------------------------
// NeuroNetStoryStar

NeuroNetStoryStar::NeuroNetStoryStar()
    : Field_0x32c(0)
    , CloseButton(nullptr)
    , HistoryText(nullptr)
    , HistoryShownCount(0)
    , LoadAutosaveButton(nullptr)
    , LoadSavegameButton(nullptr)
    , MainMenuButton(nullptr)
    , LoadAutosaveText(nullptr)
    , LoadSavegameText(nullptr)
    , MainMenuText(nullptr)
    , RespawnButton(nullptr)
    , NewPlayerButton(nullptr)
    , NewServerButton(nullptr)
    , RespawnText(nullptr)
    , NewPlayerText(nullptr)
    , NewServerText(nullptr)
    , MissionButton(nullptr)
    , MissionText(nullptr)
    , LogButton(nullptr)
    , LogText(nullptr)
    , bMissionMode(1)
    , SavedCursorDrawFlag(0)
    , MissionScrollY(0)
    , LogScrollY(0)
    , PendingScrollY(-1)
    , bPausedGame(0)
{
    // Inlined into FUN_004bd030 (0x004bd07c). Deviation: retail leaves the other control
    // pointers (and +0x32c, +0x37d, +0x380..+0x388) to Create, which writes only the layout's
    // own; SetProperty compares the clicked control against all of them, so the port zeroes
    // them.
    Pad37e[0] = 0;
    Pad37e[1] = 0;
    Pad38d[0] = 0;
    Pad38d[1] = 0;
    Pad38d[2] = 0;
    G_NeuroNetStoryStar = this;
}

NeuroNetStoryStar::~NeuroNetStoryStar()
{
    // FUN_004bb780: a game this window paused resumes (FUN_004a7690) and DAT_0067dcc8 drops.
    G_NeuroNetStoryStar = nullptr;
    G_bNnKeepPanelOpen = 0;
    if (bPausedGame != 0)
    {
        NnModalResumeGame(SavedCursorDrawFlag);
        bPausedGame = 0;
        G_bNnScreenUp = false;
    }
}

bool NeuroNetStoryStar::Create(Win3D* NewParent, void* Data)
{
    // FUN_004bb810 (RET 8).
    NavBarCloseService(true); // FUN_004424f0(1)
    SetMesh(kStoryStarFrameMesh, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &MeshHolder);

    // Normally the close button; when NN_MainButton forces the log (FUN_0045dcd0, no null test
    // on DAT_0066d3f0) the game pauses instead.
    if (!G_NnMainButton->GetForceMissionLog())
    {
        Vector const ClosePosition = {NnFloatBits(0x3ecf5c29), NnFloatBits(0x3e74bc6a), 0.0f};
        Vector const CloseExtents = {NnFloatBits(0x3c9374bc), NnFloatBits(0x3c9374bc), 0.0f};
        CloseButton = CreateButtonControl("StoryStarCloseButton", kStoryStarCloseMesh, nullptr,
                                          kSelectSound, nullptr, &ClosePosition, nullptr,
                                          &CloseExtents, 0, 0, 0, 0, IDS_TIP_CLOSE, 0, 0);
    }
    else
    {
        G_bNnScreenUp = true;
        SavedCursorDrawFlag = NnModalPauseGame(); // FUN_004a7670
        bPausedGame = 1;
    }

    bool const bSinglePlayer = SinglePlayer();
    Vector const TitlePosition = {NnFloatBits(0xbed70a3d), NnFloatBits(0x3e808312), 0.0f};
    CreateTextControl("StoryStarTitle", "PageHeader", &TitlePosition, nullptr,
                      NnFloatBits(0x3f59db23), NnFloatBits(0x3cf5c28f), 2.0f,
                      bSinglePlayer ? 0x610u : 0x62fu, 1, 0, 1);

    // The history text, shorter when the log is forced in multiplayer (room for three button
    // rows).
    float HistoryHeight = NnFloatBits(0x3ebc6a7f);
    if (G_NnMainButton->GetForceMissionLog() && !SinglePlayer())
        HistoryHeight = NnFloatBits(0x3e9e353f);
    Vector const HistoryOffset = {NnFloatBits(0xbec7ae14), NnFloatBits(0x3e4ccccd), 0.0f};
    HistoryText = CreateRichTextWin("StoryStarHistoryText", NnFloatBits(0x3f451eb8),
                                    HistoryHeight, &HistoryOffset, true);
    MissionScrollY = 0;
    LogScrollY = 0;
    PendingScrollY = -1;

    if (G_NnMainButton->GetForceMissionLog())
    {
        // The player died: DAT_0066d359 = 1 and the choice buttons.
        G_bNnKeepPanelOpen = 1;
        Vector const Extents = {NnFloatBits(0x3e083127), NnFloatBits(0x3cd4fdf4), 0.0f};
        if (SinglePlayer())
        {
            Vector const AutosavePosition = {NnFloatBits(0xbe8e5604), NnFloatBits(0xbe570a3d), 0.0f};
            LoadAutosaveButton = CreateWireButtonControl("LoadAutosaveButton", kSelectSound,
                                                         &AutosavePosition, &Extents, 0, 0, IDS_TIP_LOAD_THE_AUTOSAVE_GAME,
                                                         0, 0);
            Vector const SavegamePosition = {NnFloatBits(0x3e8c49ba), NnFloatBits(0xbe570a3d), 0.0f};
            LoadSavegameButton = CreateWireButtonControl("LoadSavegameButton", kSelectSound,
                                                         &SavegamePosition, &Extents, 0, 0, IDS_TIP_LOAD_PREVIOUSLY_SAVED_GAME,
                                                         0, 0);
        }
        Vector const MainMenuPosition = {NnFloatBits(0xba83126f), NnFloatBits(0xbe570a3d), 0.0f};
        MainMenuButton = CreateWireButtonControl("MainMenuButton", kSelectSound, &MainMenuPosition,
                                                 &Extents, 0, 0, IDS_TIP_GO_MAIN_MENU, 0, 0);
        if (!SinglePlayer())
        {
            Vector const RespawnPosition = {NnFloatBits(0xbe8e5604), NnFloatBits(0xbe178d50), 0.0f};
            RespawnButton = CreateWireButtonControl("RespawnButtonButton", kSelectSound,
                                                    &RespawnPosition, &Extents, 0, 0, IDS_TIP_RESPAWN_AT_PREVIOUS_BASE, 0, 0);
            Vector const NewPlayerPosition = {NnFloatBits(0xba83126f), NnFloatBits(0xbe178d50), 0.0f};
            NewPlayerButton = CreateWireButtonControl("NewPlayerButtonButton", kSelectSound,
                                                      &NewPlayerPosition, &Extents, 0, 0, IDS_TIP_SELECT_A_NEW_PLAYER, 0,
                                                      0);
            Vector const NewServerPosition = {NnFloatBits(0x3e8c49ba), NnFloatBits(0xbe178d50), 0.0f};
            NewServerButton = CreateWireButtonControl("NewServerButtonButton", kSelectSound,
                                                      &NewServerPosition, &Extents, 0, 0, IDS_TIP_SELECT_A_NEW_SERVER, 0,
                                                      0);
        }

        float const TextWidth = NnFloatBits(0x3e8624dd);
        float const TextHeight = NnFloatBits(0x3cf5c28f);
        float const TextArg6 = NnFloatBits(0x3ff33333);
        if (SinglePlayer())
        {
            Vector const AutosaveTextPosition = {NnFloatBits(0xbed16873), NnFloatBits(0xbe428f5c), 0.0f};
            LoadAutosaveText = CreateTextControl("LoadAutosaveText", kButtonTextStyle,
                                                 &AutosaveTextPosition, nullptr, TextWidth,
                                                 TextHeight, TextArg6, IDS_LOAD_AUTOSAVE, 1, 0, 1);
            Vector const SavegameTextPosition = {NnFloatBits(0x3e126e98), NnFloatBits(0xbe428f5c), 0.0f};
            LoadSavegameText = CreateTextControl("LoadSavegameText", kButtonTextStyle,
                                                 &SavegameTextPosition, nullptr, TextWidth,
                                                 TextHeight, TextArg6, IDS_STORY_STAR_LOAD_GAME, 1, 0, 1);
        }
        Vector const MainMenuTextPosition = {NnFloatBits(0xbe051eb8), NnFloatBits(0xbe428f5c), 0.0f};
        MainMenuText = CreateTextControl("MainMenuText", kButtonTextStyle, &MainMenuTextPosition,
                                         nullptr, TextWidth, TextHeight, TextArg6, IDS_MAIN_MENU, 1, 0, 1);
        if (!SinglePlayer())
        {
            Vector const RespawnTextPosition = {NnFloatBits(0xbed16873), NnFloatBits(0xbe03126f), 0.0f};
            RespawnText = CreateTextControl("RespawnTextText", kButtonTextStyle,
                                            &RespawnTextPosition, nullptr, TextWidth, TextHeight,
                                            TextArg6, IDS_RESPAWN, 1, 0, 1);
            Vector const NewPlayerTextPosition = {NnFloatBits(0xbe051eb8), NnFloatBits(0xbe03126f), 0.0f};
            NewPlayerText = CreateTextControl("NewPlayerTextText", kButtonTextStyle,
                                              &NewPlayerTextPosition, nullptr, TextWidth,
                                              TextHeight, TextArg6, IDS_NEW_PLAYER, 1, 0, 1);
            Vector const NewServerTextPosition = {NnFloatBits(0x3e126e98), NnFloatBits(0xbe03126f), 0.0f};
            NewServerText = CreateTextControl("NewServerTextText", kButtonTextStyle,
                                              &NewServerTextPosition, nullptr, TextWidth,
                                              TextHeight, TextArg6, IDS_NEW_SERVER, 1, 0, 1);
        }
    }
    else if (SinglePlayer())
    {
        // Single player: the Mission / Log toggles.
        Vector const Extents = {NnFloatBits(0x3e083127), NnFloatBits(0x3cd4fdf4), 0.0f};
        Vector const MissionPosition = {NnFloatBits(0xbe4fdf3b), NnFloatBits(0xbe570a3d), 0.0f};
        MissionButton = CreateWireButtonControl("MissionButton", kSelectSound, &MissionPosition,
                                                &Extents, 0, 0, IDS_TIP_VIEW_MISSION_INFORMATION, 0, 0);
        Vector const MissionTextPosition = {NnFloatBits(0xbeab020c), NnFloatBits(0xbe408312), 0.0f};
        MissionText = CreateTextControl("MissionText", kButtonTextStyle, &MissionTextPosition,
                                        nullptr, NnFloatBits(0x3e883127), NnFloatBits(0x3cf5c28f),
                                        2.0f, IDS_STORY_STAR_MISSION, 1, 0, 1);
        Vector const LogPosition = {NnFloatBits(0x3e4dd2f2), NnFloatBits(0xbe570a3d), 0.0f};
        LogButton = CreateWireButtonControl("LogButton", kSelectSound, &LogPosition, &Extents, 0, 0,
                                            IDS_TIP_VIEW_PERSONAL_LOG, 0, 0);
        Vector const LogTextPosition = {NnFloatBits(0x3d8b4396), NnFloatBits(0xbe408312), 0.0f};
        LogText = CreateTextControl("LogText", kButtonTextStyle, &LogTextPosition, nullptr,
                                    NnFloatBits(0x3e89374c), NnFloatBits(0x3cf5c28f), 2.0f, IDS_LOG,
                                    1, 0, 1);
    }

    // Single player with no best path and no forced log opens on the log; otherwise on the
    // objectives.
    bool bMission = true;
    if (G_BestPaths.empty() && !G_NnMainButton->GetForceMissionLog() && SinglePlayer())
    {
        bMissionMode = 0;
        bMission = false;
    }
    SetMissionMode(bMission);

    SetOffset(0.0f, 0.0f, 0.0f);
    Flags = static_cast<unsigned char>(Flags & ~(kWin3DActive | kWin3DVisible));
    return Win3D::Create(NewParent, Data);
}

void NeuroNetStoryStar::SetMissionMode(bool bMission)
{
    // FUN_004bbfb0 (RET 4). The current page's scroll (FUN_00579970) is kept per page.
    int ScrollX = 0;
    int ScrollY = 0;
    HistoryText->GetScrollOrigin(&ScrollX, &ScrollY);
    if (bMissionMode != 0)
        MissionScrollY = ScrollY;
    else
        LogScrollY = ScrollY;

    // The new page, and its scroll for the next Draw.
    bMissionMode = static_cast<unsigned char>(bMission ? 1 : 0);
    PendingScrollY = bMission ? MissionScrollY : LogScrollY;

    // With both toggles, the chosen one highlighted (property 0xc).
    if (MissionButton != nullptr && LogButton != nullptr)
    {
        uintptr_t const bOn = bMission ? 1u : 0u;
        uintptr_t const bOff = bMission ? 0u : 1u;
        MissionButton->SetProperty(kWinPropLit, bOn, 0);
        MissionText->SetProperty(kWinPropLit, bOn, 0);
        LogButton->SetProperty(kWinPropLit, bOff, 0);
        LogText->SetProperty(kWinPropLit, bOff, 0);
    }

    RebuildHistoryText();
}

bool NeuroNetStoryStar::ProcessMessage(unsigned Msg, unsigned A, unsigned B)
{
    // LAB_004bc090 (RET 0xc). Neither message reaches WinControl's slot 23.
    (void)A;
    (void)B;
    if (Msg == kWinMsgShow)
    {
        // Onto the parent's position, shown.
        if (Parent != nullptr)
            SetPosition(&Parent->Position);
        Flags = static_cast<unsigned char>(Flags | kWin3DActive | kWin3DVisible);
        return true;
    }
    if (Msg == kWinMsgHide)
    {
        // Unlinked and deleted with the subtree.
        Win3DReparent(this, nullptr);
        Win3DDeleteTree(this);
        return true;
    }
    return false;
}

intptr_t NeuroNetStoryStar::SetProperty(int Msg, uintptr_t A, uintptr_t B)
{
    // LAB_004bc110 (RET 0xc). Only 0x26 (a click, A = the control) is handled; everything else,
    // an unknown control included, returns 0 without reaching WinControl's slot 42.
    (void)B;
    if (Msg != kWinNotifyClick)
        return 0;
    WinControl* const Clicked = reinterpret_cast<WinControl*>(A);

    if (Clicked == CloseButton)
    {
        // NN_MainButton's panel closes (FUN_0045a460), the NavBar collapses.
        NnMainButtonOnModalOpen();
        NavBarCloseService(true); // FUN_004424f0(1)
        return 1;
    }
    if (Clicked == MissionButton)
    {
        SetMissionMode(true);
        return 1;
    }
    if (Clicked == LogButton)
    {
        SetMissionMode(false);
        return 1;
    }
    if (Clicked == LoadAutosaveButton)
    {
        NnMainButtonOnModalOpen();
        NavBarCloseService(true);
        LoadAutosave(); // FUN_004bc830
        return 1;
    }
    if (Clicked == LoadSavegameButton)
    {
        NnMainButtonOnModalOpen();
        NavBarCloseService(true);
        OpenNnLoadSave(kNnLoadSaveModeStoryStar); // FUN_00488970(3)
        return 1;
    }
    if (Clicked == MainMenuButton)
    {
        NnMainButtonOnModalOpen();
        NavBarCloseService(true);
        SetClientQuitRequested(true); // FUN_005b2c50: DAT_0067ecbd = 1
        return 1;
    }
    if (Clicked == RespawnButton)
    {
        // DAT_0066d35a = 1, intro mode 4, USER_EXIT_GAME (0xc5).
        NnMainButtonOnModalOpen();
        NavBarCloseService(true);
        G_bNnStoryStarKeepPending = 1;
        MenuNavSetIntroModeRequest(4); // FUN_00564b10(4)
        HudPostCommand(USER_EXIT_GAME, 0);
        return 1;
    }
    if (Clicked == NewPlayerButton)
    {
        NnMainButtonOnModalOpen();
        NavBarCloseService(true);
        MenuNavSetIntroModeRequest(2);
        HudPostCommand(USER_EXIT_GAME, 0);
        return 1;
    }
    if (Clicked == NewServerButton)
    {
        // The server link goes first (FUN_005a8260).
        NnMainButtonOnModalOpen();
        NavBarCloseService(true);
        ShutdownServerConnection();
        MenuNavSetIntroModeRequest(3);
        HudPostCommand(USER_EXIT_GAME, 0);
        return 1;
    }
    return 0;
}

void NeuroNetStoryStar::RebuildHistoryText()
{
    // FUN_004bc2a0 (thiscall).
    RichTextWin* const Target = HistoryText;
    Target->ClearContent();
    RenderDisplayList Rdl;
    {
        StyleNode Style(kTextStyleBody);
        AppendNodeClone(Rdl, Style);
    }

    // The count shown is remembered; an empty history reads ids 0x40f.
    HistoryShownCount = static_cast<int>(G_StoryStarHistory.size());
    if (G_StoryStarHistory.size() == 0)
    {
        LoadIdsIntoRdl(IDS_NO_MISSION_INFORMATION, Rdl);
    }
    else
    {
        bool bAnyShown = false;       // [ESP+0xe]
        bool bCurrentFound = false;   // [ESP+0xf]
        for (std::list<FmtStr>::iterator It = G_StoryStarHistory.begin();
             It != G_StoryStarHistory.end(); ++It)
        {
            // The entry formatted with 'M' values.
            FmtStr* const Entry = &*It;
            FormatFmtStrMadLib(Entry, G_NnTextScratchB, G_NnTextScratchCapacity, true);
            wchar_t const* Text = G_NnTextScratchB;

            if (bMissionMode != 0)
            {
                // Objectives only. The first one matching a waypoint of the current best path
                // is highlighted (StyleNode 0x3d0a), every other one plain (0x9ca4).
                if (G_NnTextScratchB[0] == L'*')
                    continue;
                bool bMatch = false;
                if (!bCurrentFound)
                {
                    int const WaypointCount = BestPathGetWaypointCount(); // FUN_004c4fb0
                    for (int Index = 0; Index < WaypointCount; ++Index)
                    {
                        FBestPathWaypoint* const Waypoint = BestPathGetWaypoint(Index); // FUN_004c4ff0
                        if (Waypoint == nullptr)
                            continue;
                        // Both formatted without 'M' values into the two halves of
                        // DAT_0066dc60.
                        FmtStr Marker(Waypoint->Marker);
                        StoryStarResolveIds(&Marker);
                        int const Half = G_NnTextScratchCapacity / 2;
                        FormatFmtStrMadLib(&Marker, G_NnTextScratchA, Half, false);
                        wchar_t* const Second = G_NnTextScratchA + Half;
                        FormatFmtStrMadLib(Entry, Second, Half, false);
                        if (wcscmp(Second, G_NnTextScratchA) == 0)
                        {
                            bMatch = true;
                            break;
                        }
                    }
                }
                if (bMatch)
                {
                    bCurrentFound = true;
                    StyleNode Style(kTextStyleBodyHighlight);
                    AppendNodeClone(Rdl, Style);
                }
                else
                {
                    StyleNode Style(kTextStyleBody);
                    AppendNodeClone(Rdl, Style);
                }
            }
            else
            {
                // Log lines only, without their '*'.
                if (G_NnTextScratchB[0] != L'*')
                    continue;
                Text = G_NnTextScratchB + 1;
            }

            if (bAnyShown)
            {
                wcscpy(G_NnTextScratchA, L"\n"); // DAT_005d0a08
                AppendTextMaybeXmlRdl(G_NnTextScratchA,
                                      static_cast<unsigned>(wcslen(G_NnTextScratchA)), Rdl, false);
            }

            // Ids 0x723 entries are highlighted and not prefixed.
            bool bHeading = false;
            if (Entry->MadLibId == kIdsLogHeading)
            {
                bHeading = true;
                StyleNode Style(kTextStyleBodyHighlight);
                AppendNodeClone(Rdl, Style);
            }

            // A text without ':' gets a prefix: objectives ids 0x626 (0x3db for the first one
            // while the log is forced), log lines ids 0x63c.
            if (wcschr(G_NnTextScratchB, L':') == nullptr && !bHeading)
            {
                unsigned Prefix = 0x63c;
                if (bMissionMode != 0)
                {
                    if (G_NnMainButton->GetForceMissionLog() && !bAnyShown)
                        Prefix = 0x3db;
                    else
                        Prefix = 0x626;
                }
                GetIdsStringWWithRawFallback(Prefix, G_NnTextScratchA, G_NnTextScratchCapacity);
                wcscat(G_NnTextScratchA, Text);
                AppendTextMaybeXmlRdl(G_NnTextScratchA,
                                      static_cast<unsigned>(wcslen(G_NnTextScratchA)), Rdl, false);
            }
            else
            {
                AppendTextMaybeXmlRdl(Text, static_cast<unsigned>(wcslen(Text)), Rdl, false);
            }
            bAnyShown = true;
        }
    }

    Target->AppendContent(Rdl);
}

void NeuroNetStoryStar::LoadAutosave()
{
    // FUN_004bc830 (thiscall; `this` unused).
    if (!SinglePlayer())
    {
        // Multiplayer: intro mode 4 and USER_EXIT_GAME.
        MenuNavSetIntroModeRequest(4);
        HudPostCommand(USER_EXIT_GAME, 0);
        return;
    }

    // The character list (FUN_005aa680 == 1), then the first record flagged as the auto-save
    // (+0x201).
    CHARACTER_ID CharId;
    if (G_LoginMgr.RequestCharacterInfo() == 1)
    {
        int Count = 0;
        MetaNode<CCharacterSet::CharacterInfo>* Node = nullptr;
        while (G_LoginMgr.Characters.traverse(Node, true))
            Count = Count + 1;
        for (int Index = 0; Index < Count; ++Index)
        {
            CCharacterSet::CharacterInfo* const Info = G_LoginMgr.CharacterAt(Index); // FUN_005aaca0
            if (Info->bIsAutoSave != 0)
            {
                CharId = Info->Id;
                break;
            }
        }
    }
    else
    {
        FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s", "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_StoryStar.cpp",
              0x6d1, "Failed to retrieve available save games\n");
    }

    // Found: reload it.
    if (CharId.Buffer[0] != 0)
    {
        QueueLoadGameCharacter(&CharId, true);
        return;
    }
    // Not found: the load/save screen instead.
    FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s", "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_StoryStar.cpp",
          0x6db, "Failed to find character to reload\n");
    OpenNnLoadSave(kNnLoadSaveModeStoryStar);
}

void NeuroNetStoryStar::Draw()
{
    // FUN_004bc940: WinControl's draw, then a pending scroll applied (FUN_005798b0(0, y)).
    WinControl::Draw();
    if (PendingScrollY >= 0)
    {
        HistoryText->SetScrollOrigin(0, PendingScrollY);
        PendingScrollY = -1;
    }
}

void NeuroNetStoryStar::Update()
{
    // FUN_004bc970: the base update, then a rebuild when the history changed size.
    Win3D::Update();
    if (HistoryShownCount != static_cast<int>(G_StoryStarHistory.size()))
        RebuildHistoryText();
}

// ---------------------------------------------------------------------------------------------
// MissionLogMoveToNNWindow / MissionLogMoveFromNNWindow

MissionLogMoveToNNWindow::MissionLogMoveToNNWindow()
    : Icon(nullptr)
{
    // Inlined into FUN_004bd2c0 (0x004bd2fc). Retail leaves +0x34c to Create; the port zeroes it.
}

MissionLogMoveToNNWindow::~MissionLogMoveToNNWindow()
{
    // FUN_004bd510.
}

bool MissionLogMoveToNNWindow::Create(Win3D* NewParent, void* Data)
{
    // FUN_004bcd30 (RET 8).
    Vector const Start = {0.0f, NnFloatBits(0x3e947ae1), NnFloatBits(0xbfa00000)};
    Vector const Zero = {0.0f, 0.0f, 0.0f};
    Icon = CreateButtonControl("DummyMissionLog", kStoryStarIconMesh, nullptr, nullptr, nullptr,
                               &Start, nullptr, &Zero, 0, 0, 0, 0, 0, 0, 0);

    // Over 0.3 s from the middle to the mission-log button.
    Vector const End = {NnFloatBits(0x3ed0e561), NnFloatBits(0x3eeb020c), NnFloatBits(0xbfa00000)};
    ButtonMover::Start(NnFloatBits(0x3e99999a));
    AddButton(Icon, &Start, &End);

    SetOffset(0.0f, 0.0f, 0.0f);
    return Win3D::Create(NewParent, Data);
}

void MissionLogMoveToNNWindow::Update()
{
    // FUN_004bce50: once the slide is over (FUN_0055e280) the window deletes itself with its
    // subtree; otherwise the base update and the mover.
    if (!ButtonMover::IsActive())
    {
        Win3DDeleteTree(this);
        return;
    }
    Win3D::Update();
    ButtonMover::Update();
}

MissionLogMoveFromNNWindow::MissionLogMoveFromNNWindow()
{
    // Inlined into FUN_004bd3f0 (0x004bd42c).
}

bool MissionLogMoveFromNNWindow::Create(Win3D* NewParent, void* Data)
{
    // FUN_004bceb0 (RET 8). The icon starts at the button.
    Vector const Start = {NnFloatBits(0x3ed0e561), NnFloatBits(0x3eeb020c), NnFloatBits(0xbfa00000)};
    Vector const Zero = {0.0f, 0.0f, 0.0f};
    Icon = CreateButtonControl("DummyMissionLog", kStoryStarIconMesh, nullptr, nullptr, nullptr,
                               &Start, nullptr, &Zero, 0, 0, 0, 0, 0, 0, 0);

    // Over 0.2 s back to the middle.
    Vector const End = {0.0f, NnFloatBits(0x3e947ae1), NnFloatBits(0xbfa00000)};
    ButtonMover::Start(NnFloatBits(0x3e4ccccd));
    AddButton(Icon, &Start, &End);

    SetOffset(0.0f, 0.0f, 0.0f);
    return Win3D::Create(NewParent, Data);
}
