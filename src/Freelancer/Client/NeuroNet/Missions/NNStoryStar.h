// The mission log and the mission-objective banner: the history list of log lines and objectives
// (NeuroNetStoryStar), the fading banner for new objectives (MissionObjectiveWindow) and the two
// windows that fly the log icon to and from its button.
//
// Server messages reach the lists through IClient slot 70 (FUN_004b9c60) and slot 97
// (FUN_004ba430); NN_MainButton's update ticks them (FUN_004bc990).
//
// Retail: freelancer.exe, Client\nn\NN_StoryStar.cpp (004b9890..004bd5d0).

#pragma once

// The data model is two VC6 std::list<FmtStr> (0x20-byte nodes {next, prev, FmtStr}):
//   the HISTORY  (alloc byte DAT_00672330, head DAT_00672334, size DAT_00672338) -- the log the
//                NeuroNetStoryStar window lists; entries whose text starts with '*' are log
//                lines, the others mission objectives (static init LAB_004b9950, atexit
//                LAB_004b9990);
//   the PENDING  (DAT_00672324 / DAT_00672328 / DAT_0067232c) -- objectives waiting to be shown
//                by the MissionObjectiveWindow banner (LAB_004b9a00 / LAB_004b9a40).
// Server messages reach it through IClient slot 70 (FUN_004b9c60) and slot 97 (FUN_004ba430);
// NN_MainButton's update ticks it (FUN_004bc990).
//
// Four WinFactory classes live here:
//   NeuroNetStoryStar          WINFACTORY DAT_006723c0 (LAB_004b9890 -> FUN_004bcfc0), Create
//                              FUN_004bd030: operator_new(0x390); vftable 0x005d5b74; instance
//                              DAT_006723fc. NN_MainButton's mission-log panel (0x67) makes it.
//   MissionObjectiveWindow     WINFACTORY DAT_00672394 (LAB_004b98c0 -> FUN_004bd100), Create
//                              FUN_004bd170: operator_new(0x340); vftable 0x005d5a8c; instance
//                              DAT_00672400. The fading objective banner.
//   MissionLogMoveToNNWindow   WINFACTORY DAT_00672368 (LAB_004b98f0 -> FUN_004bd250), Create
//                              FUN_004bd2c0: operator_new(0x350); vftable 0x005d5dd4,
//                              ButtonMover face 0x005d5e8c. The log icon flying to the button.
//   MissionLogMoveFromNNWindow WINFACTORY DAT_0067233c (LAB_004b9920 -> FUN_004bd380), Create
//                              FUN_004bd3f0: operator_new(0x350); vftable 0x005d5eac,
//                              ButtonMover face 0x005d5f64. RTTI: derives from the ToNN class.

#include "Interface/Controls/ButtonMover.h"
#include "Interface/WinControl.h"

#include "Common/Text.h"

#include <list>
#include <stddef.h>

class CNNTextControl;
class CRichTextWin;

// Retail FUN_004bb140 (NN_StoryStar.cpp:0x2b3). Appends one ids-string (via
// GetIDsStringWWithRawFallback) at *pCursor, advancing it by the copied wchar count; FDUMPs a
// warning on a lookup miss. If the copy exactly fills the buffer up to pEnd, the last wchar is
// clobbered with a NUL so a fully-packed buffer still comes out terminated (matches retail's
// pointer-rewind-and-zero tail).
void AppendIDsStringOrWarn(wchar_t** cursor, wchar_t* end, unsigned int ids);

// Retail FUN_004ba830 (NN_StoryStar.cpp, cdecl) -- the first Val of Fmt whose TypeTag is Tag and
// whose Flags (the per-kind running index) is Index; null when there is none.
FmtStr::Val const* FmtStrFindValue(FmtStr const* fmt, unsigned char index, unsigned short tag);

// Retail FUN_004ba860 (NN_StoryStar.cpp, cdecl) -- the story star's own mad-lib formatter (not
// MiscUtil's FmtStr::Sprintf): Fmt's template ids expanded against its Val list into Dest.
// "%[digits][v<digit>]<code>" escapes: ! B F G I L M R S Z d s; 'M' only with
// bIncludeMission. Returns the characters written, terminator excluded. An empty template
// leaves Dest untouched (retail writes nothing then).
int FormatFmtStrMadLib(FmtStr const* fmt, wchar_t* dest, int destChars, bool includeMission);

// ---------------------------------------------------------------------------------------------
// MissionObjectiveWindow (RTTI .?AVMissionObjectiveWindow@@ : WinControl), 0x340 bytes.
//
// vftable 0x005d5a8c -- WinControl's 0x005e5e44 with four overrides:
//   0 FUN_004bb1c0 (scalar deleting dtor around FUN_004bb1e0), 9 FUN_004bb270 Create,
//   11 LAB_004bb390 Update, 13 FUN_004bb680 Draw.
class CMissionObjectiveWindow : public CWinControl  // retail: MissionObjectiveWindow
{
public:
    // Inlined into FUN_004bd170 (0x004bd1a8).
    CMissionObjectiveWindow();
    // FUN_004bb1e0
    ~CMissionObjectiveWindow() override;

    // slot 9 FUN_004bb270 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_004bb390
    void Update() override;
    // slot 13 FUN_004bb680
    void Draw() override;

    // FUN_004bb6b0 (thiscall) -- the first pending objective into the text (property 0x1d),
    // new lines dropped; one other than ids 0x762 also becomes the "last objective".
    void ShowFrontObjective();

    float m_Elapsed;                  // +0x32c -- time in the current phase
    unsigned char m_Holding;         // +0x330 -- fully shown, counting m_HoldTime down
    unsigned char m_FadingIn;        // +0x331 -- ctor 1
    unsigned char m_Alpha;            // +0x332 -- ctor 0xff; the last alpha sent to the text
    float m_HoldTime;                 // +0x334 -- ctor 2.5f
    // +0x338 -- set when another NeuroNet window cut the banner short; the pending objective
    // then stays queued instead of being popped when the banner goes.
    unsigned char m_Interrupted;
    CNNTextControl* m_Text;            // +0x33c -- "MissionObjectiveText"

private:
    CMissionObjectiveWindow(CMissionObjectiveWindow const&) = delete;
    CMissionObjectiveWindow& operator=(CMissionObjectiveWindow const&) = delete;
};

static_assert(sizeof(void*) != 4 || sizeof(CMissionObjectiveWindow) == 0x340,
              "retail CMissionObjectiveWindow is 0x340 bytes (0x004bd189)");
static_assert(sizeof(void*) != 4 || offsetof(CMissionObjectiveWindow, m_Elapsed) == 0x32c,
              "CMissionObjectiveWindow +0x32c");
static_assert(sizeof(void*) != 4 || offsetof(CMissionObjectiveWindow, m_HoldTime) == 0x334,
              "CMissionObjectiveWindow +0x334");
static_assert(sizeof(void*) != 4 || offsetof(CMissionObjectiveWindow, m_Text) == 0x33c,
              "CMissionObjectiveWindow +0x33c");

// ---------------------------------------------------------------------------------------------
// NeuroNetStoryStar (RTTI .?AVNeuroNetStoryStar@@ : WinControl), 0x390 bytes.
//
// vftable 0x005d5b74 -- WinControl's with six overrides:
//   0 FUN_004bb760 (scalar deleting dtor around FUN_004bb780), 9 FUN_004bb810 Create,
//   11 FUN_004bc970 Update, 13 FUN_004bc940 Draw, 23 LAB_004bc090 ProcessMessage,
//   42 LAB_004bc110 SetProperty.
//
// Two layouts, chosen in Create by NN_MainButton's force-mission-log flag (+0x52f): normally a
// close button and, in single player, the Mission / Log toggles over the history text; when
// the flag is up (the player died) the load-game / main-menu buttons (single player) or respawn
// / new player / new server (multiplayer) instead, with the game paused.
class CNNStoryStar : public CWinControl  // retail: NeuroNetStoryStar
{
public:
    // Inlined into FUN_004bd030 (0x004bd068).
    CNNStoryStar();
    // FUN_004bb780
    ~CNNStoryStar() override;

    // slot 9 FUN_004bb810 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_004bc970
    void Update() override;
    // slot 13 FUN_004bc940
    void Draw() override;
    // slot 23 LAB_004bc090 (RET 0xc) -- 0xef01 show / 0xef02 tear down
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 LAB_004bc110 (RET 0xc) -- 0x26, a button was clicked
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // FUN_004bbfb0 (RET 4) -- switch the history text between the objectives (true) and the log
    // (false), keeping each one's scroll position.
    void SetMissionMode(bool mission);
    // FUN_004bc2a0 -- rebuild the history text from the history list.
    void RebuildHistoryText();
    // FUN_004bc830 -- "Load Autosave": reload the auto-save character.
    void LoadAutosave();

    int Field_0x32c;                // +0x32c -- never written or read by this class
    CWinControl* m_CloseButton;        // +0x330 "StoryStarCloseButton"
    CRichTextWin* m_HistoryText;       // +0x334 "StoryStarHistoryText"
    int m_HistoryShownCount;          // +0x338 -- DAT_00672338 when the text was built
    CWinControl* m_LoadAutosaveButton; // +0x33c
    CWinControl* m_LoadSavegameButton; // +0x340
    CWinControl* m_MainMenuButton;     // +0x344
    CWinControl* m_LoadAutosaveText;   // +0x348
    CWinControl* m_LoadSavegameText;   // +0x34c
    CWinControl* m_MainMenuText;       // +0x350
    CWinControl* m_RespawnButton;      // +0x354
    CWinControl* m_NewPlayerButton;    // +0x358
    CWinControl* m_NewServerButton;    // +0x35c
    CWinControl* m_RespawnText;        // +0x360
    CWinControl* m_NewPlayerText;      // +0x364
    CWinControl* m_NewServerText;      // +0x368
    CWinControl* m_MissionButton;      // +0x36c
    CWinControl* m_MissionText;        // +0x370
    CWinControl* m_LogButton;          // +0x374
    CWinControl* m_LogText;            // +0x378
    unsigned char m_MissionMode;     // +0x37c -- ctor 1
    unsigned char m_SavedCursorDrawFlag; // +0x37d -- FUN_004a7670's result
    int m_MissionScrollY;             // +0x380
    int m_LogScrollY;                 // +0x384
    int m_PendingScrollY;             // +0x388 -- applied by the next Draw, then -1
    unsigned char m_PausedGame;      // +0x38c -- Create paused the game (FUN_004a7670)

private:
    CNNStoryStar(CNNStoryStar const&) = delete;
    CNNStoryStar& operator=(CNNStoryStar const&) = delete;
};

static_assert(sizeof(void*) != 4 || sizeof(CNNStoryStar) == 0x390,
              "retail CNNStoryStar is 0x390 bytes (0x004bd049)");
static_assert(sizeof(void*) != 4 || offsetof(CNNStoryStar, m_HistoryText) == 0x334,
              "CNNStoryStar +0x334");
static_assert(sizeof(void*) != 4 || offsetof(CNNStoryStar, m_MissionButton) == 0x36c,
              "CNNStoryStar +0x36c");
static_assert(sizeof(void*) != 4 || offsetof(CNNStoryStar, m_MissionMode) == 0x37c,
              "CNNStoryStar +0x37c");
static_assert(sizeof(void*) != 4 || offsetof(CNNStoryStar, m_PendingScrollY) == 0x388,
              "CNNStoryStar +0x388");
static_assert(sizeof(void*) != 4 || offsetof(CNNStoryStar, m_PausedGame) == 0x38c,
              "CNNStoryStar +0x38c");

// ---------------------------------------------------------------------------------------------
// MissionLogMoveToNNWindow (RTTI .?AVMissionLogMoveToNNWindow@@ : WinControl, ButtonMover at
// +0x32c), 0x350 bytes. The story-star icon ("DummyMissionLog") sliding from the middle of the
// screen to the mission-log button; it deletes itself once the slide ends.
//
// vftable 0x005d5dd4: 0 FUN_004bd4f0 (scalar deleting dtor around FUN_004bd510),
// 9 FUN_004bcd30 Create, 11 FUN_004bce50 Update. The ButtonMover face 0x005d5e8c keeps
// ButtonMover's two slots (LAB_00401e90 / LAB_0043d8a0).
// retail: MissionLogMoveToNNWindow
class CMissionLogMoveToNNWindow : public CWinControl, public CButtonMover
{
public:
    // Inlined into FUN_004bd2c0 (0x004bd2f9), with the ButtonMover ctor FUN_0055dec0.
    CMissionLogMoveToNNWindow();
    // FUN_004bd510 -- the mover's list freed, then the WinControl dtor.
    ~CMissionLogMoveToNNWindow() override;

    // slot 9 FUN_004bcd30 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_004bce50 -- shared with MissionLogMoveFromNNWindow
    void Update() override;

    CWinControl* m_Icon;               // +0x34c "DummyMissionLog"

private:
    CMissionLogMoveToNNWindow(CMissionLogMoveToNNWindow const&) = delete;
    CMissionLogMoveToNNWindow& operator=(CMissionLogMoveToNNWindow const&) = delete;
};

// MissionLogMoveFromNNWindow (RTTI .?AVMissionLogMoveFromNNWindow@@ :
// MissionLogMoveToNNWindow), 0x350 bytes. The same icon sliding back out of the button.
// vftable 0x005d5eac: 0 FUN_004bd4f0, 9 FUN_004bceb0 Create, 11 FUN_004bce50 Update.
// retail: MissionLogMoveFromNNWindow
class CMissionLogMoveFromNNWindow : public CMissionLogMoveToNNWindow
{
public:
    // Inlined into FUN_004bd3f0 (0x004bd429).
    CMissionLogMoveFromNNWindow();

    // slot 9 FUN_004bceb0 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
};

// ---------------------------------------------------------------------------------------------
// The data model.

// DAT_00672330..0x00672338 -- the history (front = newest).
extern std::list<FmtStr> g_StoryStarHistory;
// DAT_00672324..0x0067232c -- the objectives waiting for the banner (front = shown next).
extern std::list<FmtStr> g_StoryStarPending;
// DAT_0067230c -- the last objective the banner showed (or the deferred 0x549c one); static
// init LAB_004b9ab0, atexit LAB_004b9b10 (~FmtStr).
extern FmtStr g_StoryStarLastObjective;
// DAT_00672404 -- g_StoryStarLastObjective holds something the button can re-show.
extern unsigned char g_StoryStarHasLastObjective;
// DAT_00672400 -- the MissionObjectiveWindow (ctor sets, dtor FUN_004bb1e0 clears).
extern CMissionObjectiveWindow* g_MissionObjectiveWindow;
// DAT_006723fc -- the NeuroNetStoryStar (ctor sets, dtor FUN_004bb780 clears).
extern CNNStoryStar* g_NNStoryStar;
// DAT_00672408 -- seconds with nothing to show (FUN_004bc990); the banner's Create compares it
// with 0.5 to decide whether the log icon flies back out.
extern float g_StoryStarIdleTime;
// DAT_0067240c -- a rank reached in single player (IClient slot 117) not yet announced.
extern int g_StoryStarRankUp;

// FUN_004b9b20 (cdecl) -- g_StoryStarRankUp = Rank. Callers: IClient slot 117 in single player
// (0x0053e23f), and 0 from the connect-list resets (0x004c4baa, 0x004c4cab).
void StoryStarSetRankUp(int rank);
// FUN_004b9b30 (cdecl) -- g_StoryStarHasLastObjective = 0. Caller: the base load 0x00439b11.
void StoryStarForgetLastObjective();
// FUN_004b9b40 (cdecl) -- with a last objective, nothing pending and no banner: queue it again.
// Caller: NN_MainButton's event 0x6e (0x0045cb39).
void StoryStarRequeueLastObjective();
// FUN_004b9bb0 (cdecl) -- unless DAT_0066d35a, drop the pending objectives and the last
// objective flag; then tear the banner down. Callers: 0x0043d33c, 0x0043d3ee, 0x0043d40a,
// 0x0043d532 (MissionBriefing), 0x0045a189 (NN shutdown), 0x0049f71b (nav map abort),
// 0x004c4ba3, 0x004c4ca4 (connect-list resets).
void StoryStarReset();
// FUN_004b9c60 (cdecl) -- a mission message of kind Type (IClient slot 70, 0x005a5ba9; the
// lost-ship path 0x00471efe).
void StoryStarOnMissionMessage(FmtStr const* text, int type);
// FUN_004b9f90 (cdecl) -- queue an objective for the banner.
void StoryStarPushPending(FmtStr const* text);
// FUN_004ba0f0 (cdecl) -- keep only the log lines of the history, re-send it to the server in
// single player, and drop the pending objectives.
void StoryStarPruneHistory();
// FUN_004ba2a0 (cdecl) -- add an entry to the front of the history (single player: send it).
void StoryStarAddHistory(FmtStr const* text);
// FUN_004ba430 (cdecl) -- replace the history with the server's packed log (IClient slot 97,
// 0x0053c43a): +0x04 the record count, the FmtStr records from +0x08, Size bytes in all.
void StoryStarLoadHistory(unsigned char* data, int size);
// FUN_004ba5a0 (cdecl) -- turn the game ids in Text's values into ids-string ids in place.
void StoryStarResolveIDs(FmtStr* text);
// FUN_004bc990 (cdecl) -- the per-frame driver: show the banner for the next pending objective
// (or the rank-up) when no other NeuroNet window is in the way. Caller: NN_MainButton::Update
// (0x0045c949).
void StoryStarTick();
