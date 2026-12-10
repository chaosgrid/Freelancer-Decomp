// Declarations of the key command and accelerator group tables read from KeyMap.ini, and of
// the functions that load, save, look up and change key bindings.
//
// Retail: freelancer.exe, Client\Interface\KeyMap.cpp.

#pragma once

#include <list>
#include <string>
#include <vector>

struct HUDCmdRecord;

enum KeyCmdState : unsigned
{
    KEY_CMD_STATE_KEY_DOWN = 1,
    KEY_CMD_STATE_KEY_UP = 2,
    KEY_CMD_STATE_REPEAT = 4,
    KEY_CMD_STATE_SHIFT_IGNORE = 8,
};

enum KeyModifier : unsigned
{
    KEY_MOD_NONE = 0,
    KEY_MOD_SHIFT = 1,
    KEY_MOD_CONTROL = 4,
    KEY_MOD_ALT = 0x10,
};

// The key codes a binding and a mouse event use for the mouse, below the Windows virtual-key
// codes: Mouse.cpp makes them as -1 minus the button index, the wheel being index 8.
enum MouseKey : int
{
    MOUSE_KEY_BUTTON0 = -1,
    MOUSE_KEY_BUTTON1 = -2,
    MOUSE_KEY_BUTTON2 = -3,
    MOUSE_KEY_BUTTON3 = -4,
    MOUSE_KEY_BUTTON4 = -5,
    MOUSE_KEY_BUTTON5 = -6,
    MOUSE_KEY_BUTTON6 = -7,
    MOUSE_KEY_BUTTON7 = -8,
    MOUSE_KEY_WHEEL = -9,
};

struct KeyBinding
{
    int VirtualKey;
    unsigned Modifiers;
};

// One [KeyCmd]: an entry of the KeyCmd list. New entries are copies of a template whose only
// non-zero field is StateMask = KEY_CMD_STATE_KEY_DOWN.
struct KeyCmd
{
    unsigned NicknameID;               // index into the KeyMap nickname table (UserCmd)
    unsigned IDsName;                  // ids_name
    unsigned IDsInfo;                  // ids_info
    unsigned StateMask;                // KeyCmdState bits
    std::vector<KeyBinding> Bindings;

    // The state / modifier gate for one binding against the event being routed.
    bool BindingMatchesState(KeyBinding const* binding, HUDCmdRecord const* record) const;
};

// One [KeyMap] group: an entry of the group list.
struct KeyMapGroup
{
    std::string Nickname;
    std::list<KeyCmd*> Commands;
};

// Load interface/KeyMap.ini. Returns the group count (>0 = ok).
int LoadKeyMapINI(char const* relPath, bool fatal);

// Load the UserKeyMap.ini override (clears existing bindings, re-applies).
int LoadUserKeyMapINI(char const* fullPath);

// Write the live bindings to UserKeyMap.ini (options Controls OK/Apply).
int SaveUserKeyMapINI(char const* fullPath);

// "interface/KeyMap.ini".
char const* GetKeyMapINIRelPath();

// Ensure the path buffer holds "<user data>/UserKeyMap.ini"; return that buffer.
char const* EnsureUserKeyMapPath();

// USER_* nickname -> KeyCmd (nullptr if unknown / unloaded).
KeyCmd* FindKeyCmdByNickname(char const* nickname);

// Update / erase / insert one binding on the KeyCmd with nicknameID.
// newVirtualKey == 0 erases the (oldVirtualKey, oldModifiers) pair; otherwise replaces or
// appends.
bool UpdateKeyCmdBinding(unsigned nicknameID, int newVirtualKey, unsigned newModifiers,
                         int oldVirtualKey, unsigned oldModifiers);

// Accelerator group by nickname (nullptr if missing).
KeyMapGroup* FindKeyMapGroup(char const* groupNickname);

// The first call loads KeyMap + UserKeyMap; always activates the named group.
bool RegisterAcceleratorGroup(char const* groupNickname);

// Remove the named group from the active list.
void UnregisterAcceleratorGroup(char const* groupNickname);

// Route one pumped message: WM_KEYDOWN/KEYUP/SYSKEY*/CHAR fill the event record, go to the
// handler registry as USER_KEY or USER_CHAR, then through the held-key list and the active
// accelerator groups. True = consumed (skip TranslateMessage / DispatchMessage).
bool KeyMapRouteInputMessage(unsigned message, unsigned wparam, unsigned lparam);

// Route one queued mouse event: the event kind (MOUSE_KEY_BUTTON0..7 -> USER_BUTTON0..7,
// MOUSE_KEY_WHEEL -> USER_WHEEL, else USER_NONE) in mode 2, then the active accelerator
// groups' bindings on that key. True = consumed.
bool KeyMapRouteMouseEvent(HUDCmdRecord const* event);

// Filled by the binding lookups below (NicknameID + one binding).
struct KeyBindingLookup
{
    unsigned NicknameID;
    int VirtualKey;
    unsigned Modifiers;
};

// Over every KeyCmd with nicknameID: the first whose binding list has
// bindingIndex fills VirtualKey / Modifiers (true).
bool KeyMapFindCommandBinding(unsigned nicknameID, KeyBindingLookup* out, unsigned bindingIndex);
// bindingIndex 0 / 1. Callers: CNNPreferences::AddKeyRow.
bool KeyMapFindPrimaryBinding(unsigned nicknameID, KeyBindingLookup* out);
bool KeyMapFindAltBinding(unsigned nicknameID, KeyBindingLookup* out);
// The first KeyCmd with nicknameID, or null.
struct KeyCmd* FindKeyCmdByID(unsigned nicknameID);
// GetKeyState: Shift 1 | Ctrl 4 | Alt 0x10.
unsigned KeyMapGetModifierState();

// Walk the active accelerator groups; the first binding of nicknameID.
bool KeyMapFindActiveBinding(unsigned nicknameID, KeyBindingLookup* out);

// Is any binding of nicknameID held right now: its modifiers all down and its key down, or for
// MOUSE_KEY_BUTTON0..2 the matching mouse button bit.
bool KeyMapIsCommandHeld(unsigned nicknameID);

// Format VirtualKey + Modifiers into dest (GetKeyNameText / IDS fallbacks).
void KeyMapFormatBindingName(KeyBindingLookup const* binding, wchar_t* dest, unsigned destChars);
