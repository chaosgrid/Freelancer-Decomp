// The load / save game window: a list of the saved characters (name and date columns), the info
// panel of the selected one, the description edit box (save mode) and the Save, Load, Delete,
// Main Menu and Resume buttons.
//
// Retail: freelancer.exe, Client\nn\NN_LoadSave.cpp, class NN_LoadSave.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/Controls/UIListBoxBase.h"
#include "Interface/WinControl.h"

#include "Server/IServerTypes.h"
#include "Server/CharacterSet.h"

#include <stddef.h>

#include <string>
#include <vector>

class CNNButtonControl;
class CNNTextControl;
class CRichTextEditWin;
class CUIScroll;

// One row of the list.
struct NNLoadSaveEntry
{
    CharacterSet::CharacterInfo* Info; // the g_LoginMgr record
    std::wstring Time;                  // FiletimeToWstring of the record's timestamp
    std::wstring Name;                  // NNLoadSaveEntryText(Info)
};

// The window's mode, the int the factory payload points at. NN_LOAD_SAVE_MODE_STORY_STAR is a
// load with no way back (from the story star): Delete, Resume and the close box are hidden and
// USER_CANCEL is ignored.
enum
{
    NN_LOAD_SAVE_MODE_LOAD = 1,
    NN_LOAD_SAVE_MODE_SAVE = 2,
    NN_LOAD_SAVE_MODE_STORY_STAR = 3,
};

// CNNLoadSave::m_ConfirmMode: which question the confirm dialog is asking (the answer comes back
// through WIN_MSG_CONFIRM_ANSWER).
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
    CNNLoadSave();
    // The members and the bases go in reverse order.
    ~CNNLoadSave() override;

    // data points at the mode.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // USER_CANCEL closes the window except in NN_LOAD_SAVE_MODE_STORY_STAR.
    bool OnEvent(unsigned msgID) override;

    // Save under the edit box's name (or a generated one); an existing save of
    // that name asks first (the confirm dialog, LOAD_SAVE_CONFIRM_OVERWRITE).
    void SaveGame();
    // Rebuild the list from a fresh character list.
    void RefreshSaveList();
    // Show row index in the info panel and set the buttons; -1 clears.
    void SelectSave(int index);
    // Load row index: queue the character, close, fade in.
    void LoadSave(int index);

private:
    // The software-cursor draw flag saved when the window opened.
    unsigned char m_CursorDrawFlag;
    int m_Mode;
    // The question the open confirm dialog asks (LoadSaveConfirm).
    int m_ConfirmMode;
    // Main menu confirmed: Update closes the window and posts USER_EXIT_GAME.
    unsigned char m_ExitToMainMenu;
    // USER_ENTER saves only when set; Draw sets it once m_ListRefreshed is.
    unsigned char m_SaveAllowed;
    // The list has been refilled since the last save.
    unsigned char m_ListRefreshed;
    std::vector<NNLoadSaveEntry> m_Entries;
    // IDS_SAVE_LOWERCASE, the prefix of generated save names.
    std::wstring m_SaveNamePrefix;
    int m_SaveNamePrefixLength;
    // The number the next generated name gets.
    int m_NextSaveNumber;
    // The character the save overwrites (first byte 0 = a new save).
    CharacterID m_OverwriteID;
    // The name the save is made under.
    wchar_t m_SaveName[0x20];
    CWinControl* m_Title;
    CNNButtonControl* m_Buttons[5];
    CNNTextControl* m_ButtonTexts[5];
    unsigned char m_ButtonEnabled[5];
    CUIListBoxBase m_NameList;
    float m_NameListOffset[3];
    CUIListBoxBase m_TimeList;
    float m_TimeListOffset[3];
    int m_VisibleRows;
    CUIScroll* m_Scroll;
    // The description text, button and edit box exist in save mode only, else they are null.
    CWinControl* m_DescripText;
    CNNButtonControl* m_DescripButton;
    CRichTextEditWin* m_DescripEdit;
    CWinControl* m_InfoTitles[4];                 // location, credits, rank, ship
    CWinControl* m_InfoValues[4];                 // location, credits, rank, ship
    CNNButtonControl* m_CloseButton;

private:
    // The close every path takes: restore the cursor flag, release the mouse, delete the window.
    void ResumeAndDelete();
    // Both lists emptied and unselected, then SelectSave(-1).
    void ClearListsAndSelection();
    // For WIN_NOTIFY_HIGHLIGHT / WIN_NOTIFY_UNHIGHLIGHT: the caption of the button, or null for
    // another sender.
    CWinControl* ButtonTextFor(uintptr_t button) const;
};

// Unless an NN_LoadSave exists, builds one with mode as its payload, places it at {0, 0, 0}
// (WIN_PROP_PLACE_AT_OFFSET) and captures the mouse. Callers: CNNPause (save and load), the
// story star (NN_LOAD_SAVE_MODE_STORY_STAR).
void OpenNNLoadSave(int mode);

// The text a save is listed under: the descripStrID string loaded into g_NNLoadSaveText (an
// error logged on a miss, the buffer returned either way), else the Description string.
// Callers: RefreshSaveList and code outside the NeuroNet.
wchar_t const* NNLoadSaveEntryText(CharacterSet::CharacterInfo const* info);

// The string-resource buffer of NNLoadSaveEntryText and SelectSave.
extern wchar_t g_NNLoadSaveText[0x100];
