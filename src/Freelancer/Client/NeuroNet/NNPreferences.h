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
// Pages (+0x7f4 m_CurPage / +0x7f8 m_ReqPage): 0 key map, 1 "interface" (m_InterfaceOptions, the video mode
// cycle lives here), 2 "video" (m_VideoOptions), 3 "audio" (m_AudioOptions), 4 credits, 5 close, 6 escape.
//
// Retail std::vector is 16 bytes (allocator byte + three pointers); the port's is not, so the
// layout is retail's only up to +0x504. Retail offsets past it are in the comments.

#include "Interface/KeyMap.h"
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
    PREF_PAGE_INTERFACE = 1,  // m_InterfaceOptions
    PREF_PAGE_VIDEO = 2,      // m_VideoOptions
    PREF_PAGE_AUDIO = 3,      // m_AudioOptions
    PREF_PAGE_CREDITS = 4,
    PREF_PAGE_CLOSE = 5,
    PREF_PAGE_ESCAPE = 6
};

// One optlist.ini row (0x18 bytes); FUN_004afe30 initialises every int to -1 and every byte to 0.
struct PrefOption
{
    int ID;                 // +0x00 ids of the caption, also the option's key
    int InfoIDs;            // +0x04 the rollover text
    int DefaultValue;            // +0x08 -1: none
    int Minimum;
    int Maximum;
    unsigned char Slider;  // +0x14 slider (else toggle)
    unsigned char DisabledInGame;
    unsigned char Header;  // +0x16 caption only

    // FUN_004afd80 (RET 8) -- one optlist.ini "option" line into the row; Seed also seeds
    // the matching perf option.
    void ParseLine(INIReader& reader, bool seed);
};

// KeyRow::BindingKind.
enum KeyBindingKind
{
    KEY_BINDING_NONE = 0,           // no command
    KEY_BINDING_PRIMARY_ONLY = 1,
    KEY_BINDING_PRIMARY_AND_ALT = 2,  // has an alternate binding
    KEY_BINDING_NO_PRIMARY = 3       // only the alternate is bound
};

// One key map row (0x2c bytes) -- the primary and the alternate binding and the command data.
struct KeyRow
{
    KeyBindingLookup Primary;
    KeyBindingLookup Alt;
    int NameIDs;
    int InfoIDs;
    unsigned CommandID;
    int BindingKind;      // +0x24 KeyBindingKind
    unsigned char Editable;
};

// Retail +0x8cc: ten {Width, Height, Bpp} modes (five resolutions at 16 bpp, then at 32).
struct PrefVideoMode
{
    int Width;
    int Height;
    int Bpp;
};

// The 0x18-byte record IRenderPipeline slot 10 fills (rp8 FUN_06d084f2 writes +0x00..+0x10).
struct PipelineDisplayMode
{
    int Index;
    int Width;
    int Height;
    int RefreshRate;
    int Format;      // +0x10 FUN_005b7010(0) before the call
    int Field14;     // +0x14 seeded with FUN_005b7010(0) before the call; rp8 FUN_06d084f2 writes only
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
    ~CNNPreferences() override;

    // Data == null -> opened in game.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // The machine-score seeding of the graphics defaults.
    static bool SeedGraphicsDefaults();

    // FUN_004abdf0 for the file-local helpers that inline its callers' sequences.
    void SetRowsHiddenPublic(bool hide) { SetRowsHidden(hide); }

    bool IsClosed() const { return m_Closed != 0; }

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    unsigned char m_Closed;
    unsigned char m_InGame;
    unsigned char m_SeedMode;
    int m_SelWidth;
    unsigned char m_SelColor32;      // +0x334 the chosen mode is 32-bit colour
    CWinControl* m_BigBox;             // +0x338 "big box" (main menu only)
    // The original has two pointers here (+0x33c, +0x340) that nothing writes or reads.
    CNNTextControl* m_Title;           // +0x344 "Screen Title"
    CWinControl* m_CloseButton;        // +0x348 "PreferencesCloseButton" (in game only)
    CNNButtonControl* m_PageButtons[6]; // +0x34c keymap, interface, Video, Audio, Credits, MainMenu
    CNNTextControl* m_PageTexts[6];    // +0x364 the same order
    CNNTextControl* m_CommandRows[13]; // +0x37c "ICommand_Row%d"
    CNNTextControl* m_KeyRows[13];     // +0x3b0 "IKey_Row%d"
    CNNTextControl* m_KeyAltRows[13];  // +0x3e4 "IKey_alt_Row%d"
    CWireStaticControl* m_StaticRows[14]; // +0x418 "Istatics_Row%d"
    CWireButtonControl* m_KeyBtnRows[13];    // +0x450 "IBtn_Row%d"
    CWireButtonControl* m_KeyAltBtnRows[13]; // +0x484 "IBtn_alt_Row%d"
    CUIScroll* m_KeyScroll;            // +0x4b8 "keymap_scroll"
    CNNTextControl* m_KeyColumn1;
    CNNTextControl* m_KeyColumn2;
    // The group tabs: two arrays of four of which three are used (retail walks both with one
    // pointer, the texts at button + 0x10: 004ae590, 004aeb20).
    CWireButtonControl* m_GroupButtons[4]; // +0x4c4 "IGroup_Btn_Row%d"
    CNNTextControl* m_GroupTexts[4];   // +0x4d4 "IGroup_Txt_Row%d"
    CWinControl* m_SetKeyFrame;        // +0x4e4 "m_SetKeyFrame"
    CNNTextControl* m_DialogText[3];   // +0x4e8 Text1..3
    CWireButtonControl* m_OverwriteButton;
    CWireButtonControl* m_DialogCancelButton;
    CNNTextControl* m_DialogButtonText[2];
    std::vector<PrefOption> m_InterfaceOptions;  // +0x504 page 1
    // The original has a vector here (+0x514) that is constructed and destroyed only.
    std::vector<PrefOption> m_AudioOptions;  // +0x524 page 3
    // The original has a vector here (+0x534) that is constructed and destroyed only.
    std::vector<PrefOption> m_VideoOptions;  // +0x544 page 2
    // The original has a vector here (+0x554) that is constructed and destroyed only.
    CUIScroll* m_VideoModeCycle;       // +0x564 "video_mode_cycle"
    CWireStaticControl* m_VideoBox;
    CWireStaticControl* m_VideoBox2;   // +0x56c "video_mode_box2"
    CNNTextControl* m_VideoModeText;
    CNNTextControl* m_OptTitleText[14];
    CNNTextControl* m_OptText[14];
    CNNButtonControl* m_OptToggle[14];
    CNNTextControl* m_OptToggleText[14];
    CUIScroll* m_OptScroll[14];
    CNNTextControl* m_ScrollTextLeft[14];
    CNNTextControl* m_ScrollTextRight[14];
    CNNTextControl* m_SmallText[14];
    CWireButtonControl* m_SmallButton[14];
    CNNTextControl* m_SmallButtonText[14];
    CWireStaticControl* m_StaticBar;
    CWireButtonControl* m_CancelButton;
    CNNTextControl* m_CancelText;
    CWireButtonControl* m_DefaultsButton;
    CNNTextControl* m_DefaultsText;
    float m_Snapshot[14];
    CRichTextWin* m_CreditsText;
    int m_CurPage;
    int m_ReqPage;
    std::vector<KeyRow> m_KeyGroups[3];
    int m_GroupNameIDs[3];
    int m_CurGroup;
    double m_Anim;                    // +0x840 (-2.0 from Create)
    unsigned char m_Dirty;
    unsigned char m_Creating;
    unsigned char m_ConfirmMode;     // +0x84a the "apply changes?" dialog
    unsigned char m_PausedGame;
    unsigned char m_KeyCapture;
    unsigned char m_VideoConfirm;
    KeyRow m_CaptureRow;
    unsigned char m_CaptureAlt;
    unsigned char m_ConflictAlt;
    unsigned char m_Conflict;
    int m_ConflictRow;
    int m_ConflictCategory;
    unsigned m_ConflictCommand;
    double m_FlipAngle;
    double m_FlipSpeed;
    unsigned char m_Flipping;
    unsigned char m_FlipHalf;
    unsigned char m_ClosingAnim;
    double m_CreditsScroll;
    double m_CreditsSpeed;
    int m_CurWidth;
    unsigned char m_CurColor32;      // +0x8bc the current mode is 32-bit colour
    double m_ConfirmCountdown;
    unsigned char m_ApplyingPreset;
    PrefVideoMode m_Modes[PREF_VIDEO_MODE_COUNT];
    unsigned char m_ModeAvail[PREF_VIDEO_MODE_COUNT];
    int m_ModeCount;
    int m_CycleIndex[PREF_VIDEO_MODE_COUNT];
    unsigned char m_BigVram;
    // Port-only: the heights belonging to m_SelWidth and m_CurWidth. The original identifies a mode
    // by its width and the 32-bit flag, since its list has one height per width; the port's list
    // can hold two heights of one width (1280x720 and 1280x960), so the page compares the height
    // as well.
    int m_SelHeight;
    int m_CurHeight;

private:
    // FUN_004abdf0 (RET 4) -- hide / show the current page's row widgets.
    void SetRowsHidden(bool hide);
    // Show the set-key / confirm dialog.
    void ShowKeyDialog();
    // Try to bind the captured command to (Vk, Mods).
    bool TryBindKey(int vk, unsigned mods);
    // FUN_004ade00 (RET 8) -- a copy of m_KeyGroups[Category] (3: the empty static).
    std::vector<KeyRow> GetCategoryRows(int category) const;
    // Every widget of option row Index hidden.
    void HideOptionRow(int index);
    // The video confirm dialog hidden, the rows shown and the option texts clickable again.
    void HideVideoConfirmDialog();
    // The toggle text of Row; a negative Row reaches back into the toggle buttons.
    CWinControl* ToggleTextSlot(int row);
    // The colours and enabled states of option row Index, greyed or live.
    void SetOptionRowGreyed(int index, bool greyed);
    // The same for m_CurGroup.
    std::vector<KeyRow> GetCurGroupRows() const;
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
    void GotoRequestedPage();
    // FUN_004af120 (RET 0x10; this unused)
    bool FindVideoMode(struct RenderMode* out, int width, int height, int bpp) const;
    void LoadKeyList(char const* path);
    void AddKeyRow(int commandID, int category);
    void FillKeyRows(int first);
    void BeginKeyCapture(int row, bool alt);
    // FUN_004afe30 (RET 4) -- each option line through PrefOption::ParseLine (FUN_004afd80).
    bool LoadOptList(char const* path);
    void ApplyPercent(int percent);
    void TakeSnapshot();
    void Revert(bool apply);
    void RefreshRows(int id);
    void SetSliderOption(int id, int value, int row);
    // FUN_004b1c00 (RET 8; the port adds the height)
    bool TryApplyVideoMode(int width, int height, unsigned char b32);
    void SetToggleOption(int id, int value, int row);
    void UpdateDirty(int id, float value);
    void ShowRowTip(int row);
    void ProbeModes(int arg);
    void ShowConfirmDialog(bool show);
    void CancelChanges();
    // Port-only: the dialog hide + row restore sequence retail inlines (see the .cpp).
    void CloseKeyDialogRestoreRows();
    // Port-only: the "dirty, cancel enabled, reload keylist, refill" block retail inlines.
    void MarkKeyMapDirtyAndReload();
};
