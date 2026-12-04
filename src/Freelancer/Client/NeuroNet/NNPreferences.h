// The options window: the key map, the three option pages built from interface/optlist.ini, the
// credits, and the in-game close box.
//
// RTTI NN_Preferences : WinControl. Opened by NN_Pause and by PageOptions (the main menu).
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#pragma once

// WINFACTORY<NN_Preferences> DAT_006721d0 "NN_Preferences": static init LAB_004a9270 (factory
// ctor FUN_004b28e0, atexit LAB_004a9290 -> FUN_00579380), Create FUN_004b2950
// (operator_new(0x980), the ctor inlined).
//
// vftable 0x005d4a5c (one table only) -- WinControl's with these overrides:
//   0 FUN_004a95e0 (scalar deleting dtor around FUN_004a9600), 9 FUN_004a9790 Create,
//   11 FUN_004ab6e0 Update, 13 FUN_004abdb0 Draw, 19 FUN_004ada40 MouseEvent,
//   20 FUN_004adac0 KeyEvent, 23 FUN_004ada30 (OutputDebugString "OnMessage\n", false),
//   42 FUN_004ac0a0 SetProperty.
// IDataViewOwner face +0x7c vftable 0x005d4a4c. No Event::Handler face.
//
// Openers: NN_Pause::DoAction action 4 (payload 0 -> in-game) and PageOptions::Create
// (payload 1 -> main menu); PageOptions polls m_Closed (+0x32c).
//
// Pages (+0x7f4 m_CurPage / +0x7f8 m_ReqPage): 0 key map, 1 "interface" (m_OptionsA, the video mode
// cycle lives here), 2 "video" (m_OptionsC), 3 "audio" (m_OptionsB), 4 credits, 5 close, 6 escape.
//
// Retail std::vector is 16 bytes (allocator byte + three pointers); the port's is not, so the
// layout is asserted only up to +0x504. Retail offsets past it are in the comments.

#include "Interface/WinControl.h"

#include <stddef.h>
#include <vector>

class CNNButtonControl;
class CNNTextControl;
class CRichTextWin;
class CUIScroll;
class CWireButtonControl;
class CWireStaticControl;
class INIReader;

// CNNPreferences::m_CurPage / m_ReqPage (+0x7f4 / +0x7f8); see the page list above. 5 (the close button
// or main menu button) and 6 (escape) only ever occur as the requested page.
enum PrefPage
{
    PREF_PAGE_KEY_MAP = 0,
    PREF_PAGE_INTERFACE = 1,  // m_OptionsA
    PREF_PAGE_VIDEO = 2,      // m_OptionsC
    PREF_PAGE_AUDIO = 3,      // m_OptionsB
    PREF_PAGE_CREDITS = 4,
    PREF_PAGE_CLOSE = 5,
    PREF_PAGE_ESCAPE = 6
};

// One optlist.ini row (0x18 bytes); FUN_004afe30 initialises every int to -1 and every byte to 0.
struct PrefOption
{
    int m_ID;                 // +0x00 ids of the caption, also the option's key
    int m_InfoIDs;            // +0x04 the rollover text
    int m_DefaultValue;            // +0x08 -1: none
    int m_Minimum;                // +0x0c
    int m_Maximum;                // +0x10
    unsigned char m_Slider;  // +0x14 slider (else toggle)
    unsigned char m_DisabledInGame;   // +0x15
    unsigned char m_Header;  // +0x16 caption only

    // FUN_004afd80 (RET 8) -- one optlist.ini "option" line into the row; Seed also seeds
    // the matching perf option.
    void ParseLine(INIReader& reader, bool seed);
};
static_assert(sizeof(PrefOption) == 0x18, "retail optlist row is 0x18 bytes");

// KeyRow::bindingKind.
enum KeyBindingKind
{
    KEY_BINDING_NONE = 0,           // no command
    KEY_BINDING_PRIMARY_ONLY = 1,
    KEY_BINDING_PRIMARY_AND_ALT = 2,  // has an alternate binding
    KEY_BINDING_NO_PRIMARY = 3       // only the alternate is bound
};

// One key map row (0x2c bytes) -- two KeyBindingLookup-shaped triples and the command data.
struct KeyRowKey
{
    unsigned nicknameID; // +0x00
    int virtualKey;      // +0x04
    unsigned modifiers;  // +0x08
};
struct KeyRow
{
    KeyRowKey primary;   // +0x00
    KeyRowKey alt;       // +0x0c
    int nameIDs;          // +0x18
    int infoIDs;          // +0x1c
    unsigned commandID;   // +0x20
    int bindingKind;      // +0x24 KeyBindingKind
    unsigned char editable; // +0x28
};
static_assert(sizeof(KeyRow) == 0x2c, "retail key row is 0x2c bytes");

// Retail +0x8cc: ten {Width, Height, Bpp} modes (five resolutions at 16 bpp, then at 32).
struct PrefVideoMode
{
    int width;
    int height;
    int bpp;
};

// The 0x18-byte record IRenderPipeline slot 10 fills (rp8 FUN_06d084f2 writes +0x00..+0x10).
struct PipelineDisplayMode
{
    int index;       // +0x00
    int width;       // +0x04
    int height;      // +0x08
    int refreshRate; // +0x0c
    int format;      // +0x10 FUN_005b7010(0) before the call
    int field14;     // +0x14 seeded with FUN_005b7010(0) before the call; rp8 FUN_06d084f2 writes only
                     // +0x00..+0x10; never read
};

// Port-only: the resolutions come from the device instead of retail's fixed five, so the table
// grows (retail: PREF_VIDEO_RESOLUTION_COUNT = 5). The layout past +0x8cc does not match retail.
// At most 32 resolutions in all: those of the desktop's shape (up to all 32 on a 4:3 desktop,
// where the original's five are among them), the original's five not among them and the
// running mode (see BuildWidescreenModeTable, Core/Widescreen.h).
constexpr int PREF_VIDEO_RESOLUTION_COUNT = 32;
constexpr int PREF_VIDEO_MODE_COUNT = PREF_VIDEO_RESOLUTION_COUNT * 2;

class CNNPreferences : public CWinControl
{
public:
    // Inlined into FUN_004b2950.
    CNNPreferences();
    // FUN_004a9600
    ~CNNPreferences() override;

    // slot 9 FUN_004a9790 (RET 8); Data == null -> opened in game.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_004ab6e0
    void Update() override;
    // slot 13 FUN_004abdb0
    void Draw() override;
    // slot 19 FUN_004ada40 (RET 4)
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // slot 20 FUN_004adac0 (RET 8)
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    // slot 23 FUN_004ada30 (RET 0xc)
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 FUN_004ac0a0 (RET 0xc)
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // FUN_004a9380 (cdecl) -- the machine-score seeding of the graphics defaults.
    static bool SeedGraphicsDefaults();

    // FUN_004abdf0 for the file-local helpers that inline its callers' sequences.
    void SetRowsHiddenPublic(bool hide) { SetRowsHidden(hide); }

    unsigned char m_Closed;          // +0x32c
    unsigned char m_InGame;          // +0x32d
    unsigned char m_SeedMode;        // +0x32e
    int m_SelWidth;                   // +0x330
    unsigned char m_Sel32;           // +0x334
    CWinControl* m_BigBox;             // +0x338 "big box" (main menu only)
    // Retail has two pointers at +0x33c that nothing reads or writes; the port leaves them out, so
    // every member below sits 8 lower than in retail.
    CNNTextControl* m_Title;           // +0x33c (retail +0x344) "Screen Title"
    CWinControl* m_CloseButton;        // +0x340 (retail +0x348) "PreferencesCloseButton" (in game only)
    CNNButtonControl* m_PageButtons[6]; // +0x344 (retail +0x34c) keymap, interface, Video, Audio, Credits, MainMenu
    CNNTextControl* m_PageTexts[6];    // +0x35c (retail +0x364) the same order
    CNNTextControl* m_CommandRows[13]; // +0x374 (retail +0x37c) "ICommand_Row%d"
    CNNTextControl* m_KeyRows[13];     // +0x3a8 (retail +0x3b0) "IKey_Row%d"
    CNNTextControl* m_KeyAltRows[13];  // +0x3dc (retail +0x3e4) "IKey_alt_Row%d"
    CWireStaticControl* m_StaticRows[14]; // +0x410 (retail +0x418) "Istatics_Row%d"
    CWireButtonControl* m_KeyBtnRows[13];    // +0x448 (retail +0x450) "IBtn_Row%d"
    CWireButtonControl* m_KeyAltBtnRows[13]; // +0x47c (retail +0x484) "IBtn_alt_Row%d"
    CUIScroll* m_KeyScroll;            // +0x4b0 (retail +0x4b8) "keymap_scroll"
    CNNTextControl* m_KeyColumn1;      // +0x4b4 (retail +0x4bc)
    CNNTextControl* m_KeyColumn2;      // +0x4b8 (retail +0x4c0)
    // The group tabs: two arrays of four of which three are used (retail walks both with one
    // pointer, the texts at button + 0x10: 004ae590, 004aeb20).
    CWireButtonControl* m_GroupButtons[4]; // +0x4bc (retail +0x4c4) "IGroup_Btn_Row%d"
    CNNTextControl* m_GroupTexts[4];   // +0x4cc (retail +0x4d4) "IGroup_Txt_Row%d"
    CWinControl* m_SetKeyFrame;        // +0x4dc (retail +0x4e4) "m_SetKeyFrame"
    CNNTextControl* m_DialogText[3];   // +0x4e0 (retail +0x4e8) Text1..3
    CWireButtonControl* m_OverwriteButton; // +0x4ec (retail +0x4f4)
    CWireButtonControl* m_DialogCancelButton; // +0x4f0 (retail +0x4f8)
    CNNTextControl* m_DialogButtonText[2]; // +0x4f4 (retail +0x4fc)
    std::vector<PrefOption> m_OptionsA;  // +0x4fc (retail +0x504) page 1
    std::vector<PrefOption> m_UnusedA;   // +0x50c (retail +0x514)
    std::vector<PrefOption> m_OptionsB;  // +0x51c (retail +0x524) page 3
    std::vector<PrefOption> m_UnusedB;   // +0x52c (retail +0x534)
    std::vector<PrefOption> m_OptionsC;  // +0x53c (retail +0x544) page 2
    std::vector<PrefOption> m_UnusedC;   // +0x54c (retail +0x554)
    CUIScroll* m_VideoModeCycle;       // +0x55c (retail +0x564) "video_mode_cycle"
    CWireStaticControl* m_VideoBox;    // +0x560 (retail +0x568)
    CWireStaticControl* m_VideoBox2;   // +0x564 (retail +0x56c)
    CNNTextControl* m_VideoModeText;   // +0x568 (retail +0x570)
    CNNTextControl* m_OptTitleText[14];   // +0x56c (retail +0x574)
    CNNTextControl* m_OptText[14];        // +0x5a4 (retail +0x5ac)
    CNNButtonControl* m_OptToggle[14];    // +0x5dc (retail +0x5e4)
    CNNTextControl* m_OptToggleText[14];  // +0x614 (retail +0x61c)
    CUIScroll* m_OptScroll[14];           // +0x64c (retail +0x654)
    CNNTextControl* m_ScrollTextLeft[14]; // +0x684 (retail +0x68c)
    CNNTextControl* m_ScrollTextRight[14]; // +0x6bc (retail +0x6c4)
    CNNTextControl* m_SmallText[14];      // +0x6f4 (retail +0x6fc)
    CWireButtonControl* m_SmallButton[14]; // +0x72c (retail +0x734)
    CNNTextControl* m_SmallButtonText[14]; // +0x764 (retail +0x76c)
    CWireStaticControl* m_StaticBar;   // +0x79c (retail +0x7a4)
    CWireButtonControl* m_CancelButton; // +0x7a0 (retail +0x7a8)
    CNNTextControl* m_CancelText;      // +0x7a4 (retail +0x7ac)
    CWireButtonControl* m_DefaultsButton; // +0x7a8 (retail +0x7b0)
    CNNTextControl* m_DefaultsText;    // +0x7ac (retail +0x7b4)
    float m_Snapshot[14];             // +0x7b0 (retail +0x7b8)
    CRichTextWin* m_CreditsText;       // +0x7e8 (retail +0x7f0)
    int m_CurPage;                    // +0x7ec (retail +0x7f4)
    int m_ReqPage;                    // +0x7f0 (retail +0x7f8)
    std::vector<KeyRow> m_KeyGroups[3]; // +0x7f4 / +0x804 / +0x814 (retail +0x7fc / +0x80c / +0x81c)
    int m_GroupNameIDs[3];            // +0x824 (retail +0x82c)
    int m_CurGroup;                   // +0x830 (retail +0x838)
    double m_Anim;                    // +0x838 (retail +0x840) (-2.0 from Create)
    unsigned char m_Dirty;           // +0x840 (retail +0x848)
    unsigned char m_Creating;        // +0x841 (retail +0x849)
    unsigned char m_ConfirmMode;     // +0x842 (retail +0x84a) the "apply changes?" dialog
    unsigned char m_PausedGame;      // +0x843 (retail +0x84b)
    unsigned char m_KeyCapture;      // +0x844 (retail +0x84c)
    unsigned char m_VideoConfirm;    // +0x845 (retail +0x84d)
    KeyRow m_CaptureRow;             // +0x848 (retail +0x850)
    unsigned char m_CaptureAlt;      // +0x874 (retail +0x87c)
    unsigned char m_ConflictAlt;     // +0x875 (retail +0x87d)
    unsigned char m_Conflict;        // +0x876 (retail +0x87e)
    int m_ConflictRow;                // +0x878 (retail +0x880)
    int m_ConflictCategory;           // +0x87c (retail +0x884)
    unsigned m_ConflictCommand;       // +0x880 (retail +0x888)
    double m_FlipAngle;               // +0x888 (retail +0x890)
    double m_FlipSpeed;               // +0x890 (retail +0x898) (360.0)
    unsigned char m_Flipping;        // +0x898 (retail +0x8a0)
    unsigned char m_FlipHalf;        // +0x899 (retail +0x8a1)
    unsigned char m_ClosingAnim;     // +0x89a (retail +0x8a2)
    double m_CreditsScroll;           // +0x8a0 (retail +0x8a8)
    double m_CreditsSpeed;            // +0x8a8 (retail +0x8b0) (20.0)
    int m_CurWidth;                   // +0x8b0 (retail +0x8b8)
    unsigned char m_Cur32;           // +0x8b4 (retail +0x8bc)
    double m_ConfirmCountdown;        // +0x8b8 (retail +0x8c0)
    unsigned char m_ApplyingPreset;  // +0x8c0 (retail +0x8c8)
    PrefVideoMode m_Modes[PREF_VIDEO_MODE_COUNT];      // +0x8c4 (retail +0x8cc)
    unsigned char m_ModeAvail[PREF_VIDEO_MODE_COUNT];  // +0x93c (retail +0x944)
    int m_ModeCount;                                  // +0x948 (retail +0x950)
    int m_CycleIndex[PREF_VIDEO_MODE_COUNT];            // +0x94c (retail +0x954)
    unsigned char m_BigVram;         // +0x974 (retail +0x97c)
    // Port-only: the heights belonging to m_SelWidth and m_CurWidth. The original identifies a mode
    // by its width and the 32-bit flag, since its list has one height per width; the port's list
    // can hold two heights of one width (1280x720 and 1280x960), so the page compares the height
    // as well.
    int m_SelHeight;
    int m_CurHeight;

private:
    // FUN_004abdf0 (RET 4) -- hide / show the current page's row widgets.
    void SetRowsHidden(bool hide);
    // FUN_004abfb0 -- show the set-key / confirm dialog.
    void ShowKeyDialog();
    // FUN_004ad600 (RET 8) -- try to bind the captured command to (Vk, Mods).
    bool TryBindKey(int vk, unsigned mods);
    // FUN_004ade00 (RET 8) -- a copy of m_KeyGroups[Category] (3: the empty static).
    std::vector<KeyRow> GetCategoryRows(int category) const;
    // FUN_004ae030 (RET 4) -- the same for m_CurGroup.
    std::vector<KeyRow> GetCurGroupRows() const;
    // FUN_004ae260 (RET 4)
    void SelectGroup(int group);
    // FUN_004ae4b0 / 4ae650 / 4ae770 / 4ae890 / 4ae9a0
    void EnterKeyMapPage();
    void EnterInterfacePage();
    void EnterVideoPage();
    void EnterAudioPage();
    void EnterCreditsPage();
    // FUN_004aeab0 / 4aebb0 / 4aeca0 / 4aed70 and the inlined credits block.
    void LeaveKeyMapPage();
    void LeaveInterfacePage();
    void LeaveVideoPage();
    void LeaveAudioPage();
    void LeaveCreditsPage();
    // The five-way switch every page change inlines.
    void LeaveCurrentPage();
    // FUN_004aee30
    void GotoRequestedPage();
    // FUN_004af120 (RET 0x10; this unused)
    bool FindVideoMode(struct DisplaySettings* out, int width, int height, int bpp) const;
    // FUN_004af230 (RET 4)
    void LoadKeyList(char const* path);
    // FUN_004af5c0 (RET 8)
    void AddKeyRow(int commandID, int category);
    // FUN_004af900 (RET 4)
    void FillKeyRows(int first);
    // FUN_004afb80 (RET 8)
    void BeginKeyCapture(int row, bool alt);
    // FUN_004afe30 (RET 4) -- each option line through PrefOption::ParseLine (FUN_004afd80).
    bool LoadOptList(char const* path);
    // FUN_004b0370 (RET 4)
    void ApplyPercent(int percent);
    // FUN_004b0530
    void TakeSnapshot();
    // FUN_004b06a0 (RET 4)
    void Revert(bool apply);
    // FUN_004b0920 (RET 4)
    void RefreshRows(int id);
    // FUN_004b1450 (RET 0xc)
    void SetSliderOption(int id, int value, int row);
    // FUN_004b1c00 (RET 8; the port adds the height)
    bool TryApplyVideoMode(int width, int height, unsigned char b32);
    // FUN_004b1d20 (RET 0xc)
    void SetToggleOption(int id, int value, int row);
    // FUN_004b1f30 (RET 8)
    void UpdateDirty(int id, float value);
    // FUN_004b2130 (RET 4)
    void ShowRowTip(int row);
    // FUN_004b2440 (RET 4)
    void ProbeModes(int arg);
    // FUN_004b2540 (RET 4)
    void ShowConfirmDialog(bool show);
    // FUN_004b2700
    void CancelChanges();
    // Port-only: the dialog hide + row restore sequence retail inlines (see the .cpp).
    void CloseKeyDialogRestoreRows();
    // Port-only: the "dirty, cancel enabled, reload keylist, refill" block retail inlines.
    void MarkKeyMapDirtyAndReload();
};

static_assert(sizeof(void*) != 4 || offsetof(CNNPreferences, m_Closed) == 0x32c, "NN_Preferences +0x32c");
static_assert(sizeof(void*) != 4 || offsetof(CNNPreferences, m_BigBox) == 0x338, "NN_Preferences +0x338");
static_assert(sizeof(void*) != 4 || offsetof(CNNPreferences, m_PageButtons) == 0x344, "NN_Preferences +0x344");
static_assert(sizeof(void*) != 4 || offsetof(CNNPreferences, m_CommandRows) == 0x374, "NN_Preferences +0x374");
static_assert(sizeof(void*) != 4 || offsetof(CNNPreferences, m_StaticRows) == 0x410, "NN_Preferences +0x410");
static_assert(sizeof(void*) != 4 || offsetof(CNNPreferences, m_KeyScroll) == 0x4b0, "NN_Preferences +0x4b0");
static_assert(sizeof(void*) != 4 || offsetof(CNNPreferences, m_GroupTexts) == 0x4cc, "NN_Preferences +0x4cc");
static_assert(sizeof(void*) != 4 || offsetof(CNNPreferences, m_DialogButtonText) == 0x4f4, "NN_Preferences +0x4f4");
static_assert(sizeof(void*) != 4 || offsetof(CNNPreferences, m_OptionsA) == 0x4fc, "NN_Preferences +0x4fc");
