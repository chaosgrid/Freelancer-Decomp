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
    int virtualKey;
    unsigned modifiers;
};

// One [KeyCmd]: the 0x20-byte payload of a DAT_0067c258 list node. New entries are copies of
// the lazily built template DAT_0067c230, whose only non-zero field is m_StateMask = 1.
struct KeyCmd
{
    unsigned m_NicknameID;               // +0x00 index into PTR_s_USER_NONE_00614dd8
    unsigned m_IDsName;                  // +0x04 ids_name
    unsigned m_IDsInfo;                  // +0x08 ids_info
    unsigned m_StateMask;                // +0x0c KeyCmdState bits
    std::vector<KeyBinding> m_Bindings; // +0x10

    // FUN_00576550 (thiscall, RET 8) -- the state / modifier gate for one binding against the
    // event being routed (DAT_0067c278).
    bool BindingMatchesState(KeyBinding const* binding, HUDCmdRecord const* record) const;
};

// One [KeyMap] group: the 0x1c-byte payload of a DAT_0067c228 list node.
struct KeyMapGroup
{
    std::string nickname;
    std::list<KeyCmd*> commands;
};

// FUN_00576bb0 -- load interface/KeyMap.ini. Returns the group count (>0 = ok).
int LoadKeyMapINI(char const* relPath, bool fatal);

// FUN_00576f40 -- load the UserKeyMap.ini override (clears existing bindings, re-applies).
int LoadUserKeyMapINI(char const* fullPath);

// FUN_005772d0 -- write the live bindings to UserKeyMap.ini (options Controls OK/Apply).
int SaveUserKeyMapINI(char const* fullPath);

// FUN_00575d60 -- "interface/KeyMap.ini".
char const* GetKeyMapINIRelPath();

// FUN_00575d70 -- ensure DAT_0067c2a0 holds "<user data>/UserKeyMap.ini"; return that buffer.
char const* EnsureUserKeyMapPath();

// FUN_00577ef0 -- USER_* nickname -> KeyCmd (nullptr if unknown / unloaded).
KeyCmd* FindKeyCmdByNickname(char const* nickname);

// FUN_00578220 -- update / erase / insert one binding on the KeyCmd with NicknameId.
// NewVirtualKey == 0 erases the (OldVirtualKey, OldModifiers) pair; otherwise replaces or
// appends.
bool UpdateKeyCmdBinding(unsigned nicknameID, int newVirtualKey, unsigned newModifiers,
                         int oldVirtualKey, unsigned oldModifiers);

// FUN_00576b60 -- accelerator group by nickname (nullptr if missing).
KeyMapGroup* FindKeyMapGroup(char const* groupNickname);

// FUN_00577490 -- the first call loads KeyMap + UserKeyMap; always activates the named group.
bool RegisterAcceleratorGroup(char const* groupNickname);

// FUN_00577590 -- remove the named group from the active list.
void UnregisterAcceleratorGroup(char const* groupNickname);

// FUN_00577850 -- route one pumped message: WM_KEYDOWN/KEYUP/SYSKEY*/CHAR fill the event record
// DAT_0067c278, go to the handler tree as kind 1 (key) or 2 (char), then through the held-key
// list and the active accelerator groups. True = consumed (skip TranslateMessage /
// DispatchMessage).
bool KeyMapRouteInputMessage(unsigned message, unsigned wparam, unsigned lparam);

// FUN_00577680 (cdecl) -- route one queued mouse event: the event kind (key -1..-8 -> 6..0xd,
// -9 wheel -> 4, else 0) in mode 2, then the active accelerator groups' bindings on that key.
// True = consumed.
bool KeyMapRouteMouseEvent(HUDCmdRecord const* event);

// Out-blob filled by FUN_00577dd0 / FUN_00577d60 (NicknameId + first binding).
struct KeyBindingLookup
{
    unsigned nicknameID; // +0x00
    int virtualKey;      // +0x04
    unsigned modifiers;  // +0x08
};

// FUN_00577e10 (cdecl) -- over every KeyCmd with NicknameId: the first whose binding list has
// BindingIndex fills VK / modifiers (true).
bool KeyMapFindCommandBinding(unsigned nicknameID, KeyBindingLookup* out, unsigned bindingIndex);
// FUN_00577e80 / FUN_00577ea0 -- BindingIndex 0 / 1. Callers: NN_Preferences::AddKeyRow.
bool KeyMapFindPrimaryBinding(unsigned nicknameID, KeyBindingLookup* out);
bool KeyMapFindAltBinding(unsigned nicknameID, KeyBindingLookup* out);
// FUN_00577ec0 (cdecl) -- the first KeyCmd with NicknameId, or null.
struct KeyCmd* FindKeyCmdByID(unsigned nicknameID);
// FUN_00575dc0 (cdecl) -- GetKeyState: Shift 1 | Ctrl 4 | Alt 0x10.
unsigned KeyMapGetModifierState();

// FUN_00577dd0 -- walk the active accelerator groups; the first binding of NicknameId.
bool KeyMapFindActiveBinding(unsigned nicknameID, KeyBindingLookup* out);

// FUN_005784a0 -- is any binding of NicknameId held right now: its modifiers all down and its
// key down, or for a mouse key -1/-2/-3 the matching bit of DAT_00616850.
bool KeyMapIsCommandHeld(unsigned nicknameID);

// FUN_00577f50 -- format virtualKey + Modifiers into Dest (GetKeyNameText / IDS fallbacks).
void KeyMapFormatBindingName(KeyBindingLookup const* binding, wchar_t* dest, unsigned destChars);
