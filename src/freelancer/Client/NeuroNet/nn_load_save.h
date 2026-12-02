// The load / save game window: a list of the saved characters (name and date columns), the info
// panel of the selected one, the description edit box (save mode) and the Save, Load, Delete,
// Main Menu and Resume buttons.
//
// RTTI NN_LoadSave : WinControl, Event::Handler.
//
// Retail: freelancer.exe, Client\nn\NN_LoadSave.cpp, class NN_LoadSave.

#pragma once

// WINFACTORY<NN_LoadSave> DAT_00671f14 "NN_LoadSave": static init LAB_00485930 (ctor
// FUN_00488ca0, atexit LAB_00485950 -> FUN_00579380), Create FUN_00488d10 (operator_new(0x178c),
// ctor FUN_00485960, slot 9; on failure the scalar deleting dtor).
//
// vftable 0x005d1d5c (45 slots, COL 0x005eb2ac) -- WinControl's 0x005e5e44 with these overrides:
//   0 FUN_00485a40 (scalar deleting dtor around FUN_00485a60), 9 LAB_00485be0 Create,
//   11 FUN_004881f0 Update, 13 FUN_00486c10 Draw, 23 LAB_00486c50, 42 LAB_00486ca0 SetProperty.
// IDataViewOwner face +0x7c vftable 0x005d1d50; Event::Handler face +0x32c vftable 0x005d1d48
// (LAB_00486b80).
//
// Modes (+0x334, the int the factory payload points at): 1 load, 2 save, 3 load with no way
// back (NN_StoryStar 0x004bc1b3 / 0x004bc908 -- Delete, Resume and the close box hidden, and
// USER_CANCEL ignored).
//
// Layout:
//   +0x000 WinControl (0x32c)
//   +0x32c Event::Handler vptr
//   +0x330 software-cursor draw flag saved when the window opened (FUN_004a7670)
//   +0x334 mode
//   +0x338 what the open NN_Confirm asks: 1 delete, 2 main menu, 3 the NN_Error raised for
//          failed saves, 4 overwrite; 0 none
//   +0x33c main menu confirmed -- Update closes the window and posts USER_EXIT_GAME (0xc5)
//   +0x33d save allowed (USER_ENTER 0xf004 saves only when set; Draw sets it once +0x33e is)
//   +0x33e the list has been refilled since the last save (FUN_004877f0's callers set it)
//   +0x340 std::vector<NNLoadSaveEntry> (VC6: allocator byte, begin +0x344, end +0x348, cap +0x34c)
//   +0x350 std::wstring -- ids 0x65d, the prefix of generated save names (VC6: +0x354 ptr,
//          +0x358 length, +0x35c capacity)
//   +0x360 that prefix's length, +0x364 the number the next generated name gets
//   +0x368 CHARACTER_ID the save overwrites (first byte 0 = a new save)
//   +0x568 wchar_t[0x20] the name the save is made under
//   +0x5a8 LoadSave_Title (TextControl)
//   +0x5ac SaveGame / LOAD_GAME / Delete / MainMenu / ResumeGame (ButtonControl), +0x5c0 their
//          captions (TextControl), +0x5d4 whether each is enabled (SelectSave writes them)
//   +0x5dc ListBox of names, +0xe8c its offset from the window; +0xe98 ListBox of dates,
//          +0x1748 its offset
//   +0x1754 visible rows (0x10 in save mode, else 0x14), +0x1758 LoadSave_Scroll (UIScroll)
//   +0x175c LoadSave_DescripText, +0x1760 LoadSave_DescripButton, +0x1764 LoadSave_Edit2
//          (UITextEdit) -- save mode only, else all three 0
//   +0x1768 / +0x176c / +0x1770 / +0x1774 location / credits / rank / ship titles,
//   +0x1778 / +0x177c / +0x1780 / +0x1784 their values (TextControl)
//   +0x1788 LoadSave_Close (ButtonControl)
//   size 0x178c
// The port keeps retail's member order; the two std containers are the current STL, so offsets
// past +0x340 are retail's in the comments only.

#include "Interface/event_handler.h"
#include "Interface/list_box.h"
#include "Interface/wincontrol_base.h"

#include "server_types.h" // CHARACTER_ID
#include "server_characterset.h" // CharacterSet::CharacterInfo

#include <stddef.h>

#include <string>
#include <vector>

class CNNButtonControl;
class CNNTextControl;
class CRichTextEditWin;
class CUIScroll;

// One row of the list (0x24 bytes in retail; element dtor FUN_00487c30, which destroys the two
// strings -- the same body folded for every {dword, wstring, wstring} record).
struct NNLoadSaveEntry
{
    CharacterSet::CharacterInfo* info; // +0x00 -- the g_LoginMgr record (FUN_005aaca0)
    std::wstring time;                  // +0x04 -- filetime_to_wstring(Info +0x228)
    std::wstring name;                  // +0x14 -- NNLoadSaveEntryText(Info) (FUN_00488b70)
};

enum
{
    NN_LOAD_SAVE_MODE_LOAD = 1,
    NN_LOAD_SAVE_MODE_SAVE = 2,
    NN_LOAD_SAVE_MODE_STORY_STAR = 3,
};

// CNNLoadSave::m_ConfirmMode (+0x338): which question NN_Confirm is asking (the answer comes back through
// WIN_MSG_CONFIRM_ANSWER).
enum LoadSaveConfirm
{
    LOAD_SAVE_CONFIRM_NONE = 0,
    LOAD_SAVE_CONFIRM_DELETE = 1,      // "Delete <name>?"
    LOAD_SAVE_CONFIRM_MAIN_MENU = 2,    // "Quit to the main menu?"
    LOAD_SAVE_CONFIRM_SAVE_FAILED = 3,  // saves failed while away (only an OK)
    LOAD_SAVE_CONFIRM_OVERWRITE = 4    // "Overwrite?"
};

class CNNLoadSave : public CWinControl, public CEventHandler
{
public:
    // FUN_00485960
    CNNLoadSave();
    // FUN_00485a60 -- vptrs back; the members and the bases go in reverse order.
    ~CNNLoadSave() override;

    // slot 9 LAB_00485be0 (RET 8); Data points at the mode.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_004881f0
    void Update() override;
    // slot 13 FUN_00486c10
    void Draw() override;
    // slot 23 LAB_00486c50 (RET 0xc)
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 LAB_00486ca0 (RET 0xc)
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face, LAB_00486b80 (RET 4)
    bool OnEvent(unsigned msgID) override;

    // FUN_00487550 -- save under the edit box's name (or a generated one); an existing save of
    // that name asks first (NN_Confirm, +0x338 = 4).
    void SaveGame();
    // FUN_004877f0 -- rebuild the list from a fresh character list (FUN_005aa680).
    void RefreshSaveList();
    // FUN_00487cb0 (RET 4) -- show row Index in the info panel and set the buttons; -1 clears.
    void SelectSave(int index);
    // FUN_004880f0 (RET 4) -- load row Index: queue the character (FUN_005b2c70), close, fade in.
    void LoadSave(int index);

    unsigned char m_CursorDrawFlag;             // +0x330
    unsigned char Pad331[3];                   // +0x331
    int m_Mode;                                  // +0x334
    int m_ConfirmMode;                           // +0x338
    unsigned char m_ExitToMainMenu;             // +0x33c
    unsigned char m_SaveAllowed;                // +0x33d
    unsigned char m_ListRefreshed;              // +0x33e
    unsigned char Pad33f;                      // +0x33f
    unsigned char m_EntriesAllocator;            // +0x340 -- the VC6 std::vector allocator byte of Entries (retail
                                               // +0x340..+0x34f)
    std::vector<NNLoadSaveEntry> m_Entries;     // retail +0x344..+0x34c
    std::wstring m_SaveNamePrefix;               // retail +0x350 (allocator byte), +0x354..+0x35c
    int m_SaveNamePrefixLength;                  // retail +0x360
    int m_NextSaveNumber;                        // retail +0x364
    CharacterID m_OverwriteID;                  // retail +0x368
    wchar_t m_SaveName[0x20];                    // retail +0x568
    CWinControl* m_Title;                         // retail +0x5a8
    CNNButtonControl* m_Buttons[5];               // retail +0x5ac
    CNNTextControl* m_ButtonTexts[5];             // retail +0x5c0
    unsigned char m_ButtonEnabled[5];           // retail +0x5d4
    unsigned char Pad5d9[3];                   // retail +0x5d9
    CUIListBoxBase m_NameList;                          // retail +0x5dc
    float m_NameListOffset[3];                   // retail +0xe8c
    CUIListBoxBase m_TimeList;                          // retail +0xe98
    float m_TimeListOffset[3];                   // retail +0x1748
    int m_VisibleRows;                           // retail +0x1754
    CUIScroll* m_Scroll;                          // retail +0x1758
    CWinControl* m_DescripText;                   // retail +0x175c
    CNNButtonControl* m_DescripButton;            // retail +0x1760
    CRichTextEditWin* m_DescripEdit;              // retail +0x1764
    CWinControl* m_InfoTitles[4];                 // retail +0x1768 location, credits, rank, ship
    CWinControl* m_InfoValues[4];                 // retail +0x1778 location, credits, rank, ship
    CNNButtonControl* m_CloseButton;              // retail +0x1788

private:
    // Port-only helper for the close retail inlines on every path (OnEvent 0x00486b93, Update
    // 0x00488261, LoadSave 0x00488149): restore the cursor flag, release the mouse, delete the
    // window.
    void ResumeAndDelete();
    // Port-only helper, inlined in retail at 0x00487211, 0x004872d2 and 0x0048774e: both lists
    // emptied and unselected, then SelectSave(-1).
    void ClearListsAndSelection();
    // 0x2c / 0x2d: the caption of the button A, or null for another sender.
    CWinControl* ButtonTextFor(uintptr_t button) const;
};

static_assert(sizeof(void*) != 4 || offsetof(CNNLoadSave, m_CursorDrawFlag) == 0x330,
              "NN_LoadSave +0x330 cursor flag");
static_assert(sizeof(void*) != 4 || offsetof(CNNLoadSave, m_Mode) == 0x334, "NN_LoadSave +0x334");
static_assert(sizeof(void*) != 4 || offsetof(CNNLoadSave, m_ConfirmMode) == 0x338,
              "NN_LoadSave +0x338");
static_assert(sizeof(void*) != 4 || offsetof(CNNLoadSave, m_ExitToMainMenu) == 0x33c,
              "NN_LoadSave +0x33c");
static_assert(sizeof(void*) != 4 || offsetof(CNNLoadSave, m_EntriesAllocator) == 0x340,
              "NN_LoadSave +0x340");

// FUN_00488970 (cdecl) -- unless an NN_LoadSave exists (FUN_0059d9c0), build one with Mode as
// its payload, SetProperty(0x42, &{0, 0, 0}, 0) and capture the mouse. Callers: NN_Pause
// 0x004a733b (2) / 0x004a73b3 (1), NN_StoryStar 0x004bc1b3 / 0x004bc908 (3).
void OpenNNLoadSave(int mode);

// FUN_00488b70 (cdecl) -- the text a save is listed under: descripStrID (+0x224) through
// FUN_004347e0 into g_NNLoadSaveText (FDUMP on a miss, the buffer either way), else the
// Description string (+0x214). Callers: FUN_004877f0 0x00487967, 0x0056b5ee, 0x0056c708,
// 0x0056ccaa.
wchar_t const* NNLoadSaveEntryText(CharacterSet::CharacterInfo const* info);

// DAT_00671ce8 -- 0x100 wide characters (up to DAT_00671ee8); the string-resource buffer of
// FUN_00488b70 and SelectSave.
extern wchar_t g_NNLoadSaveText[0x100];
