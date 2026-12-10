// The mission log and the mission-objective banner: the history list of log lines and objectives
// (CNNStoryStar), the fading banner for new objectives (MissionObjectiveWindow) and the two
// windows that fly the log icon to and from its button.
//
// Server messages reach the lists through StoryStarOnMissionMessage and StoryStarLoadHistory;
// the main button's update ticks them (StoryStarTick).
//
// Retail: freelancer.exe, Client\nn\NN_StoryStar.cpp.

#pragma once

// The data model is two std::list<FmtStr>:
//   the history (g_StoryStarHistory) -- the log the CNNStoryStar window lists; entries whose
//                text starts with '*' are log lines, the others mission objectives;
//   the pending list (g_StoryStarPending) -- objectives waiting to be shown by the
//                CMissionObjectiveWindow banner.
//
// Four window classes live here: CNNStoryStar (the main button's mission-log panel),
// CMissionObjectiveWindow (the fading objective banner), CMissionLogMoveToNNWindow (the log icon
// flying to the button) and CMissionLogMoveFromNNWindow (the icon flying back out).

#include "Interface/Controls/ButtonMover.h"
#include "Interface/WinControl.h"

#include "Common/FmtStr.h"

#include <list>
#include <stddef.h>

class CNNTextControl;
class CRichTextWin;

// Appends one ids string (via GetIDsStringWWithRawFallback) at *cursor, advancing it by the
// copied wchar count; FDUMPs a warning on a lookup miss. If the copy exactly fills the buffer up
// to end, the last wchar is overwritten with a NUL so a fully-packed buffer still comes out
// terminated.
void AppendIDsStringOrWarn(wchar_t** cursor, wchar_t* end, unsigned int ids);

// The first Val of fmt whose TypeTag is tag and whose Flags (the per-kind running index) is
// index; null when there is none.
FmtStr::Val const* FmtStrFindValue(FmtStr const* fmt, unsigned char index, unsigned short tag);

// The story star's own mad-lib formatter (not MiscUtil's FmtStr::Sprintf): fmt's template ids
// expanded against its Val list into dest. "%[digits][v<digit>]<code>" escapes:
// ! B F G I L M R S Z d s; 'M' only with includeMission. Returns the characters written,
// terminator excluded. An empty template leaves dest untouched.
int FormatFmtStrMadLib(FmtStr const* fmt, wchar_t* dest, int destChars, bool includeMission);

// ---------------------------------------------------------------------------------------------
// CMissionObjectiveWindow: the fading banner that shows the front pending objective.
class CMissionObjectiveWindow : public CWinControl  // retail: MissionObjectiveWindow
{
public:
    CMissionObjectiveWindow();
    ~CMissionObjectiveWindow() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;

    // The first pending objective into the text, new lines dropped; one other than
    // IDS_NO_LAST_OBJECTIVE also becomes the "last objective".
    void ShowFrontObjective();

private:
    float m_Elapsed;                  // time in the current phase
    unsigned char m_Holding;         // fully shown, counting m_HoldTime down
    unsigned char m_FadingIn;        // ctor 1
    unsigned char m_Alpha;            // ctor 0xff; the last alpha sent to the text
    float m_HoldTime;                 // ctor 2.5f
    // Set when another NeuroNet window cut the banner short; the pending objective then stays
    // queued instead of being popped when the banner goes.
    unsigned char m_Interrupted;
    CNNTextControl* m_Text;            // "MissionObjectiveText"

private:
    CMissionObjectiveWindow(CMissionObjectiveWindow const&) = delete;
    CMissionObjectiveWindow& operator=(CMissionObjectiveWindow const&) = delete;
};

// ---------------------------------------------------------------------------------------------
// CNNStoryStar: the mission-log window.
//
// Two layouts, chosen in Create by the main button's force-mission-log flag: normally a
// close button and, in single player, the Mission / Log toggles over the history text; when
// the flag is up (the player died) the load-game / main-menu buttons (single player) or respawn
// / new player / new server (multiplayer) instead, with the game paused.
class CNNStoryStar : public CWinControl  // retail: NeuroNetStoryStar
{
public:
    CNNStoryStar();
    ~CNNStoryStar() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    // WIN_MSG_SHOW shows the window, WIN_MSG_HIDE tears it down
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // WIN_NOTIFY_CLICK: a button was clicked
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Switch the history text between the objectives (true) and the log (false), keeping each
    // one's scroll position.
    void SetMissionMode(bool mission);
    // Rebuild the history text from the history list.
    void RebuildHistoryText();
    // "Load Autosave": reload the auto-save character.
    void LoadAutosave();

private:
    // The original has an int here that nothing writes or reads.
    CWinControl* m_CloseButton;       // "StoryStarCloseButton"
    CRichTextWin* m_HistoryText;       // "StoryStarHistoryText"
    int m_HistoryShownCount;          // the history's size when the text was built
    CWinControl* m_LoadAutosaveButton;
    CWinControl* m_LoadSavegameButton;
    CWinControl* m_MainMenuButton;
    CWinControl* m_LoadAutosaveText;
    CWinControl* m_LoadSavegameText;
    CWinControl* m_MainMenuText;
    CWinControl* m_RespawnButton;
    CWinControl* m_NewPlayerButton;
    CWinControl* m_NewServerButton;
    CWinControl* m_RespawnText;
    CWinControl* m_NewPlayerText;
    CWinControl* m_NewServerText;
    CWinControl* m_MissionButton;
    CWinControl* m_MissionText;
    CWinControl* m_LogButton;
    CWinControl* m_LogText;
    unsigned char m_MissionMode;     // ctor 1
    unsigned char m_SavedCursorDrawFlag; // NNModalPauseGame's result
    int m_MissionScrollY;
    int m_LogScrollY;
    int m_PendingScrollY;             // applied by the next Draw, then -1
    unsigned char m_PausedGame;      // Create paused the game (NNModalPauseGame)

private:
    CNNStoryStar(CNNStoryStar const&) = delete;
    CNNStoryStar& operator=(CNNStoryStar const&) = delete;
};

// ---------------------------------------------------------------------------------------------
// CMissionLogMoveToNNWindow: the story-star icon ("DummyMissionLog") sliding from the middle of
// the screen to the mission-log button; it deletes itself once the slide ends.
// retail: MissionLogMoveToNNWindow
class CMissionLogMoveToNNWindow : public CWinControl, public CButtonMover
{
public:
    CMissionLogMoveToNNWindow();
    // The mover's list freed, then the CWinControl dtor.
    ~CMissionLogMoveToNNWindow() override;

    bool Create(CWin3D* newParent, void* data) override;
    // Shared with CMissionLogMoveFromNNWindow
    void Update() override;

protected:
    CWinControl* m_Icon;               // "DummyMissionLog"

private:
    CMissionLogMoveToNNWindow(CMissionLogMoveToNNWindow const&) = delete;
    CMissionLogMoveToNNWindow& operator=(CMissionLogMoveToNNWindow const&) = delete;
};

// CMissionLogMoveFromNNWindow: the same icon sliding back out of the button.
// retail: MissionLogMoveFromNNWindow
class CMissionLogMoveFromNNWindow : public CMissionLogMoveToNNWindow
{
public:
    CMissionLogMoveFromNNWindow();

    bool Create(CWin3D* newParent, void* data) override;
};

// ---------------------------------------------------------------------------------------------
// The data model.

// The history (front = newest).
extern std::list<FmtStr> g_StoryStarHistory;
// The objectives waiting for the banner (front = shown next).
extern std::list<FmtStr> g_StoryStarPending;
// The last objective the banner showed (or the deferred one StoryStarPushPending keeps aside).
extern FmtStr g_StoryStarLastObjective;
// g_StoryStarLastObjective holds something the button can re-show.
extern unsigned char g_StoryStarHasLastObjective;
// The CMissionObjectiveWindow (its ctor sets it, its dtor clears it).
extern CMissionObjectiveWindow* g_MissionObjectiveWindow;
// The CNNStoryStar (its ctor sets it, its dtor clears it).
extern CNNStoryStar* g_NNStoryStar;
// Seconds with nothing to show (StoryStarTick); the banner's Create compares it with 0.5 to
// decide whether the log icon flies back out.
extern float g_StoryStarIdleTime;
// A rank reached in single player not yet announced.
extern int g_StoryStarRankUp;

// g_StoryStarRankUp = rank. Callers: the server's rank-up in single player, and 0 from the
// connect-list resets.
void StoryStarSetRankUp(int rank);
// g_StoryStarHasLastObjective = 0. Caller: the base load.
void StoryStarForgetLastObjective();
// With a last objective, nothing pending and no banner: queue it again. Caller: the main
// button's event 0x6e.
void StoryStarRequeueLastObjective();
// Unless g_NNStoryStarKeepPending, drop the pending objectives and the last objective flag;
// then tear the banner down. Callers: MissionBriefing, the NeuroNet shutdown, the nav map's
// abort and the connect-list resets.
void StoryStarReset();
// A mission message of kind type (the server's mission message; the lost-ship path).
void StoryStarOnMissionMessage(FmtStr const* text, int type);
// Queue an objective for the banner.
void StoryStarPushPending(FmtStr const* text);
// Keep only the log lines of the history, re-send it to the server in
// single player, and drop the pending objectives.
void StoryStarPruneHistory();
// Add an entry to the front of the history (single player: send it).
void StoryStarAddHistory(FmtStr const* text);
// Replace the history with the server's packed log: the header's record count, then the FmtStr
// records, size bytes in all.
void StoryStarLoadHistory(unsigned char* data, int size);
// Turn the game ids in text's values into ids-string ids in place.
void StoryStarResolveIDs(FmtStr* text);
// The per-frame driver: show the banner for the next pending objective (or the rank-up) when
// no other NeuroNet window is in the way. Caller: the main button's Update.
void StoryStarTick();
