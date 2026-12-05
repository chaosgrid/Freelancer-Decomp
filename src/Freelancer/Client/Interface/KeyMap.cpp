// KeyMap.ini loading and saving, the key command and accelerator group tables, and binding
// lookup and update. Declared in KeyMap.h.
//
// Retail: freelancer.exe, Client\Interface\KeyMap.cpp.

#include "KeyMap.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Common/INIReader.h"
#include "Common/CmnMisc.h" // GetFileSysPath, GetUserDataPath
#include "DACOM/DACOM.h"
#include "EventHandler.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h" // GetClientMouseButtons (DAT_00616850)
#include "Resources/StringIDs.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <list>
#include <string.h>
#include <vector>
#include <windows.h>

// Types and helpers local to this file.
namespace
{
    // Retail PTR_s_USER_NONE_00614dd8 -- 0xcc entries.
    unsigned const KEY_CMD_NICKNAME_COUNT = 0xCC;

    char const* const g_KeyCmdNicknames[KEY_CMD_NICKNAME_COUNT] = {
#include "KeyMapNicknames.inc"
    };

    // DAT_0067c254..DAT_0067c25c: every KeyCmd, by value in 0x28-byte list nodes (static init
    // LAB_00576950, atexit LAB_00576990).
    std::list<KeyCmd> g_KeyCmds;
    // DAT_0067c224..DAT_0067c22c: every [KeyMap] group, by value in 0x24-byte nodes (static init
    // LAB_00576a10, atexit LAB_00576a50).
    std::list<KeyMapGroup> g_KeyMapGroups;
    // DAT_0067c218..DAT_0067c220: the active groups, newest first (static init LAB_005773f0,
    // atexit LAB_00577430). The walkers read a node's next pointer after its body, as a list
    // iterator does.
    std::list<KeyMapGroup*> g_ActiveGroups;
    bool g_KeyMapLoaded = false;                     // DAT_0067c3b0
    char g_UserKeyMapPath[0x104] = {};                 // DAT_0067c2a0

    // DAT_0067c260..DAT_0067c268 -- the keys held down, each with the modifier mask captured at
    // its key-down (0x10-byte nodes; static init LAB_005768b0, atexit LAB_005768f0).
    struct KeyMapHeldKey
    {
        unsigned key;       // node+0x08
        unsigned modifiers; // node+0x0c
    };
    std::list<KeyMapHeldKey> g_HeldKeys;

    // The nickname lookup retail inlines in three places: stricmp against the 0xcc names in
    // order, the first match wins, no match gives 0 (USER_NONE).
    unsigned ResolveNicknameID(char const* name)
    {
        unsigned index = 0;
        for (; index < KEY_CMD_NICKNAME_COUNT; ++index)
        {
            if (_stricmp(name, g_KeyCmdNicknames[index]) == 0)
                return index;
        }
        return 0;
    }

    // The first KeyCmd in list order with this id.
    KeyCmd* FindKeyCmdByNicknameID(unsigned nicknameID)
    {
        for (std::list<KeyCmd>::iterator it = g_KeyCmds.begin(); it != g_KeyCmds.end(); ++it)
        {
            if (it->m_NicknameID == nicknameID)
                return &*it;
        }
        return nullptr;
    }

    // FUN_005765b0 -- parse one "key" value into virtualKey + Modifiers.
    bool ParseKeyValue(INIReader& reader, KeyBinding* outBinding)
    {
        outBinding->virtualKey = 0;
        outBinding->modifiers = 0;

        char const* token = reader.GetValueString(0);
        if (token == nullptr || token[0] == '\0')
            return false;

        if (token[0] == '"')
        {
            outBinding->virtualKey = (unsigned char)token[1];
        }
        else if (token[0] == '0')
        {
            unsigned parsed = 0;
            if (sscanf(token, "%X", &parsed) != 1)
            {
                outBinding->virtualKey = 0;
                return false;
            }
            outBinding->virtualKey = (int)parsed;
        }
        else
        {
            int parsed = MsvcrtAtoi(token);
            if (parsed < -8 || parsed > 0xff)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: invalid KeyMap key value (%s)",
                      "E:\\FL\\Scratch\\Source\\Client\\Interface\\KeyMap.cpp", 0x1e6, token);
            }
            outBinding->virtualKey = parsed;
        }

        unsigned paramIndex = 1;
        while (!reader.IsValueEmpty(paramIndex))
        {
            char const* mod = reader.GetValueString(paramIndex);
            if (mod == nullptr || mod[0] == '\0')
                break;
            if (_strnicmp(mod, "shift", 5) == 0)
                outBinding->modifiers = KEY_MOD_SHIFT;
            else if (_strnicmp(mod, "control", 7) == 0)
                outBinding->modifiers = KEY_MOD_CONTROL;
            else if (_strnicmp(mod, "alt", 3) == 0)
                outBinding->modifiers = KEY_MOD_ALT;
            else
                return false;
            ++paramIndex;
        }
        return true;
    }

    // FUN_005766e0 (thiscall on the KeyCmd, RET 4). Only the nickname id is reset; the other
    // fields keep whatever the caller's template put there. True when the nickname resolved.
    bool ParseKeyCmdSection(INIReader& reader, KeyCmd* cmd)
    {
        cmd->m_NicknameID = 0;

        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                // An unknown nickname stores 0 and fails at once.
                cmd->m_NicknameID = ResolveNicknameID(reader.GetValueString());
                if (cmd->m_NicknameID == 0)
                    return false;
            }
            else if (reader.IsValue("ids_name"))
            {
                // Read as a float, as retail.
                cmd->m_IDsName = (unsigned)(int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("ids_info"))
            {
                cmd->m_IDsInfo = (unsigned)(int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("state"))
            {
                // An empty first parameter means keydown; otherwise
                // every parameter up to the first empty one ORs its bit in (unknown words add
                // nothing), and a zero result becomes keydown.
                unsigned mask = 0;
                unsigned paramIndex = 0;
                if (!reader.IsValueEmpty(0))
                {
                    do
                    {
                        char const* const stateTok = reader.GetValueString(paramIndex);
                        if (_stricmp(stateTok, "keydown") == 0)
                            mask |= KEY_CMD_STATE_KEY_DOWN;
                        else if (_stricmp(stateTok, "keyup") == 0)
                            mask |= KEY_CMD_STATE_KEY_UP;
                        else if (_stricmp(stateTok, "repeat") == 0)
                            mask |= KEY_CMD_STATE_REPEAT;
                        else if (_stricmp(stateTok, "shift_ignore") == 0)
                            mask |= KEY_CMD_STATE_SHIFT_IGNORE;
                        ++paramIndex;
                    } while (!reader.IsValueEmpty(paramIndex));
                }
                if (mask == 0)
                    mask = KEY_CMD_STATE_KEY_DOWN;
                cmd->m_StateMask = mask;
            }
            else if (reader.IsValue("key"))
            {
                KeyBinding binding;
                binding.virtualKey = 0;
                binding.modifiers = 0;
                if (ParseKeyValue(reader, &binding))
                    cmd->m_Bindings.push_back(binding);
            }
        }

        return cmd->m_NicknameID != 0;
    }

    // FUN_00576410 -- the body is in EventHandler.cpp (KeyMap handler tree).
    bool DispatchKeyCommand(unsigned nicknameID, int eventKind)
    {
        return HUDDispatchCommand(nicknameID, eventKind) != 0;
    }
} // namespace

// FUN_00576550 (thiscall, RET 8) -- the state / modifier gate for one binding against the event
// being routed (DAT_0067c278).
bool KeyCmd::BindingMatchesState(KeyBinding const* binding, HUDCmdRecord const* record) const
{
    // record+0x18 (key down) selects the keydown bit, else keyup.
    unsigned const needBit =
        record->keyDown != 0 ? KEY_CMD_STATE_KEY_DOWN : KEY_CMD_STATE_KEY_UP;
    if ((m_StateMask & needBit) == 0)
        return false;

    // An auto-repeat key-down (record+0x19) needs the `repeat` bit.
    if (record->repeat != 0 && (m_StateMask & KEY_CMD_STATE_REPEAT) == 0)
        return false;

    if ((m_StateMask & KEY_CMD_STATE_SHIFT_IGNORE) != 0)
        return true;

    return binding->modifiers == record->modifiers;
}

int LoadKeyMapINI(char const* relPath, bool fatal)
{
    // FUN_00576bb0 (cdecl: path, bFatal). Appends every [KeyCmd] and [KeyMap] of the file to
    // the two lists (nothing is cleared first) and returns the number of [KeyMap] sections
    // seen; a failed open returns 0.
    char fullPath[MAX_PATH];
    GetFileSysPath(fullPath, relPath, nullptr);

    INIReader reader;
    if (!reader.Open(fullPath, fatal))
        return 0;

    // A missing or wrong first header is reported and loading goes on.
    if (!reader.ReadHeader() || !reader.IsHeader("KeyMap=1.1"))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: KeyMap file (%s) is not version 1.1",
              "E:\\FL\\Scratch\\Source\\Client\\Interface\\KeyMap.cpp", 0x2ea, fullPath);
    }

    // DAT_0067c230, the template every new KeyCmd is copied from (built on first use behind the
    // DAT_0067c250 bit).
    static KeyCmd const defaultKeyCmd = {0u, 0u, 0u, KEY_CMD_STATE_KEY_DOWN,
                                          std::vector<KeyBinding>()};

    int groupCount = 0;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("KeyCmd"))
        {
            // If the section does not resolve, the appended node is removed again.
            g_KeyCmds.push_back(defaultKeyCmd);
            if (!ParseKeyCmdSection(reader, &g_KeyCmds.back()))
                g_KeyCmds.pop_back();
        }
        else if (reader.IsHeader("KeyMap"))
        {
            ++groupCount;
            g_KeyMapGroups.push_back(KeyMapGroup());
            KeyMapGroup& group = g_KeyMapGroups.back();
            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    group.nickname = reader.GetValueString();
                }
                else if (reader.IsValue("key"))
                {
                    KeyCmd* const cmd = FindKeyCmdByNickname(reader.GetValueString(0));
                    if (cmd != nullptr)
                        group.commands.push_back(cmd);
                }
            }
        }
    }

    return groupCount;
}

int LoadUserKeyMapINI(char const* path)
{
    // FUN_00576f40 (cdecl, 1 arg). The path goes through GetFileSysPath like the base map.
    char fullPath[MAX_PATH];
    GetFileSysPath(fullPath, path, nullptr);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return 0;

    // Without a leading [KeyMap=1.1] nothing changes and 0 returns.
    if (!reader.ReadHeader() || !reader.IsHeader("KeyMap=1.1"))
        return 0;

    for (std::list<KeyCmd>::iterator it = g_KeyCmds.begin(); it != g_KeyCmds.end(); ++it)
        it->m_Bindings.clear();

    // Per [KeyCmd] section, "nickname" selects the existing KeyCmd
    // (the first with that id, or none) and every later "key" is appended to it while one is
    // selected. Nothing else in the section is read. Every [KeyCmd] section is counted.
    int sectionCount = 0;
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("KeyCmd"))
            continue;

        KeyCmd* cmd = nullptr;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                cmd = FindKeyCmdByNicknameID(ResolveNicknameID(reader.GetValueString()));
            }
            else if (reader.IsValue("key") && cmd != nullptr)
            {
                KeyBinding binding;
                binding.virtualKey = 0;
                binding.modifiers = 0;
                if (ParseKeyValue(reader, &binding))
                    cmd->m_Bindings.push_back(binding);
            }
        }
        ++sectionCount;
    }

    return sectionCount;
}

int SaveUserKeyMapINI(char const* fullPath)
{
    // FUN_005772d0 (its tail is LAB_005773ad). Writes only KeyCmds that still
    // have at least one binding; nickname 0 (USER_NONE) is skipped.
    FILE* file = fopen(fullPath, "w");
    if (file == nullptr)
        return 0;

    fprintf(file, "; Freelancer - User Key Commands\n");
    fprintf(file, "\n[KeyMap=1.1]\n");

    for (std::list<KeyCmd>::iterator it = g_KeyCmds.begin(); it != g_KeyCmds.end(); ++it)
    {
        KeyCmd* const cmd = &*it;
        if (cmd->m_Bindings.empty())
            continue;
        if (cmd->m_NicknameID == 0)
            continue;

        char const* nick = (cmd->m_NicknameID < KEY_CMD_NICKNAME_COUNT)
                               ? g_KeyCmdNicknames[cmd->m_NicknameID]
                               : "USER_NONE";
        fprintf(file, "\n[KeyCmd]\n");
        fprintf(file, "nickname = %s\n", nick);

        unsigned bindIndex = 0;
        for (; bindIndex < cmd->m_Bindings.size(); ++bindIndex)
        {
            KeyBinding const& binding = cmd->m_Bindings[bindIndex];
            fprintf(file, "key = %d", binding.virtualKey);
            if (binding.modifiers == KEY_MOD_SHIFT)
                fprintf(file, ",SHIFT\n");
            else if (binding.modifiers == KEY_MOD_CONTROL)
                fprintf(file, ",CONTROL\n");
            else if (binding.modifiers == KEY_MOD_ALT)
                fprintf(file, ",ALT\n");
            else
                fprintf(file, "\n");
        }
    }

    fclose(file);
    return 1;
}

char const* GetKeyMapINIRelPath()
{
    // FUN_00575d60.
    return "interface/KeyMap.ini";
}

char const* EnsureUserKeyMapPath()
{
    // FUN_00575d70 -- built once.
    if (g_UserKeyMapPath[0] == '\0')
    {
        GetUserDataPath(g_UserKeyMapPath);
        // An unconditional strcat (no length check), as retail.
        size_t len = strlen(g_UserKeyMapPath);
        memcpy(g_UserKeyMapPath + len, "/UserKeyMap.ini", sizeof("/UserKeyMap.ini"));
    }
    return g_UserKeyMapPath;
}

KeyCmd* FindKeyCmdByNickname(char const* nickname)
{
    // FUN_00577ef0.
    return FindKeyCmdByNicknameID(ResolveNicknameID(nickname));
}

bool KeyMapFindCommandBinding(unsigned nicknameID, KeyBindingLookup* out, unsigned bindingIndex)
{
    // FUN_00577e10: every command with this id writes Out->NicknameId.
    for (std::list<KeyCmd>::iterator it = g_KeyCmds.begin(); it != g_KeyCmds.end(); ++it)
    {
        KeyCmd* const cmd = &*it;
        if (cmd->m_NicknameID != nicknameID)
            continue;
        out->nicknameID = nicknameID;
        if (bindingIndex < cmd->m_Bindings.size())
        {
            out->virtualKey = cmd->m_Bindings[bindingIndex].virtualKey;
            out->modifiers = cmd->m_Bindings[bindingIndex].modifiers;
            return true;
        }
    }
    return false;
}

bool KeyMapFindPrimaryBinding(unsigned nicknameID, KeyBindingLookup* out)
{
    // FUN_00577e80
    return KeyMapFindCommandBinding(nicknameID, out, 0);
}

bool KeyMapFindAltBinding(unsigned nicknameID, KeyBindingLookup* out)
{
    // FUN_00577ea0
    return KeyMapFindCommandBinding(nicknameID, out, 1);
}

KeyCmd* FindKeyCmdByID(unsigned nicknameID)
{
    // FUN_00577ec0.
    return FindKeyCmdByNicknameID(nicknameID);
}

unsigned KeyMapGetModifierState()
{
    // FUN_00575dc0.
    unsigned mods = 0;
    if (GetKeyState(VK_SHIFT) < 0)
        mods = KEY_MOD_SHIFT;
    if (GetKeyState(VK_CONTROL) < 0)
        mods |= KEY_MOD_CONTROL;
    if (GetKeyState(VK_MENU) < 0)
        mods |= KEY_MOD_ALT;
    return mods;
}

bool UpdateKeyCmdBinding(unsigned nicknameID, int newVirtualKey, unsigned newModifiers,
                         int oldVirtualKey, unsigned oldModifiers)
{
    // FUN_00578220. Retail's inlined vector growth (including a COMDAT-folded
    // IDPMsgHandler::OnReceive call on reallocation) is std::vector here.
    KeyCmd* cmd = FindKeyCmdByNicknameID(nicknameID);
    if (cmd == nullptr)
        return false;

    unsigned bindIndex = 0;
    for (; bindIndex < cmd->m_Bindings.size(); ++bindIndex)
    {
        KeyBinding& binding = cmd->m_Bindings[bindIndex];
        if (binding.virtualKey != oldVirtualKey || binding.modifiers != oldModifiers)
            continue;

        if (newVirtualKey != 0)
        {
            binding.virtualKey = newVirtualKey;
            binding.modifiers = newModifiers;
            return true;
        }

        cmd->m_Bindings.erase(cmd->m_Bindings.begin() + (int)bindIndex);
        return true;
    }

    // Not found: insert only when NewVirtualKey != 0 and fewer than two bindings exist.
    if (newVirtualKey == 0)
        return false;
    if (cmd->m_Bindings.size() >= 2)
        return false;

    KeyBinding added = {};
    added.virtualKey = newVirtualKey;
    added.modifiers = newModifiers;
    cmd->m_Bindings.push_back(added);
    return false; // retail returns false after an insert too
}

KeyMapGroup* FindKeyMapGroup(char const* groupNickname)
{
    // FUN_00576b60 (cdecl). An unset nickname reads as "".
    for (std::list<KeyMapGroup>::iterator it = g_KeyMapGroups.begin(); it != g_KeyMapGroups.end();
         ++it)
    {
        if (_stricmp(it->nickname.c_str(), groupNickname) == 0)
            return &*it;
    }
    return nullptr;
}

// Helpers local to this file.
namespace
{
    void EnsureKeyMapLoaded()
    {
        // Inlined at the head of Register / UnregisterAcceleratorGroup. The flag is set only
        // after a successful load, so a failed load is retried on the next call.
        if (g_KeyMapLoaded)
            return;
        int loaded = LoadKeyMapINI("interface/KeyMap.ini", true);
        if (loaded == 0)
            return; // retail still resolves the group after a failed load
        g_KeyMapLoaded = true;
        LoadUserKeyMapINI(EnsureUserKeyMapPath());
    }
} // namespace

bool RegisterAcceleratorGroup(char const* groupNickname)
{
    // FUN_00577490.
    EnsureKeyMapLoaded();

    KeyMapGroup* const group = FindKeyMapGroup(groupNickname);
    if (group == nullptr)
    {
        MessageBoxA(nullptr, "Invalid accelerator", "Error:", MB_OK);
        return false;
    }

    for (std::list<KeyMapGroup*>::iterator it = g_ActiveGroups.begin();
         it != g_ActiveGroups.end(); ++it)
    {
        if (*it == group)
            return true;
    }
    // The newest group sits at the front and every walker goes front to back, so the most
    // recently registered group wins.
    g_ActiveGroups.push_front(group);
    return true;
}

void UnregisterAcceleratorGroup(char const* groupNickname)
{
    // FUN_00577590. An empty active list returns before any load, lookup or error box.
    if (g_ActiveGroups.empty())
        return;
    EnsureKeyMapLoaded();

    KeyMapGroup* const group = FindKeyMapGroup(groupNickname);
    if (group == nullptr)
    {
        MessageBoxA(nullptr, "Invalid accelerator", "Error:", MB_OK);
        return;
    }

    // Only the first node holding the group is removed.
    for (std::list<KeyMapGroup*>::iterator it = g_ActiveGroups.begin();
         it != g_ActiveGroups.end(); ++it)
    {
        if (*it != group)
            continue;
        g_ActiveGroups.erase(it);
        return;
    }
}

bool KeyMapRouteInputMessage(unsigned message, unsigned wparam, unsigned lparam)
{
    // FUN_00577850 (cdecl). Every message the pump reads comes through here.
    HUDCmdRecord* const record = HUDCommandRecord();

    // Every message clears the auto-repeat flag (record+0x19), including the ones that fall
    // out below.
    int mode = 1;
    record->repeat = 0;

    // Only 0x100..0x105; WM_DEADCHAR shares the "false" arm.
    unsigned kind = USER_NONE;
    switch (message)
    {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        // Repeat = previous state down, transition 0, no context bit.
        record->key = wparam;
        record->repeat = (lparam & 0xF0000000) == 0x40000000 ? 1 : 0;
        kind = USER_KEY;
        record->keyDown = 1;
        break;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        record->key = wparam;
        record->keyDown = 0;
        record->repeat = (lparam & 0xF0000000) == 0x40000000 ? 1 : 0;
        kind = USER_KEY;
        break;
    case WM_CHAR:
        record->key = 0;
        kind = USER_CHAR;
        record->keyDown = 1;
        break;
    default:
        return false;
    }

    record->windowMessage = message;
    record->wParam = wparam;
    record->lParam = lparam;

    unsigned modifiers = 0;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
        modifiers = KEY_MOD_SHIFT;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0)
        modifiers = modifiers | KEY_MOD_CONTROL;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0)
        modifiers = modifiers | KEY_MOD_ALT;
    record->modifiers = modifiers;

    // Kind 0 cannot reach here; kinds 1..2 dispatch in mode 1, anything else in mode 2.
    if (kind == USER_NONE)
        return false;
    if (kind > USER_CHAR)
        mode = 2;

    // The raw kind (1 = key, 2 = char) goes to the handler tree first.
    if (HUDDispatchCommand(kind, mode) != 0)
        return true;

    // No key (WM_CHAR) skips the held-key list and the group walk.
    if (record->key != 0)
    {
        // The live modifiers are restored only when a held key lent its own.
        bool restoreModifiers = false;
        unsigned const liveModifiers = record->modifiers;

        // Key events that are not Shift/Ctrl/Alt themselves and not an auto-repeat.
        unsigned const key = record->key;
        if (kind == USER_KEY && key != VK_SHIFT && key != VK_CONTROL && key != VK_MENU &&
            record->repeat == 0)
        {
            if (record->keyDown != 0)
            {
                KeyMapHeldKey held;
                held.key = key;
                held.modifiers = liveModifiers;
                g_HeldKeys.push_back(held);
            }
            else
            {
                // Key up: every held node with this key lends its modifiers to the record and
                // is removed; the walk continues past an erase, so the last match wins.
                std::list<KeyMapHeldKey>::iterator it = g_HeldKeys.begin();
                while (it != g_HeldKeys.end())
                {
                    if (it->key != 0 && it->key == record->key)
                    {
                        record->modifiers = it->modifiers;
                        it = g_HeldKeys.erase(it);
                        restoreModifiers = true;
                        continue;
                    }
                    ++it;
                }
            }
        }

        // Active groups (newest first) -> their KeyCmds -> each binding. The key is re-read
        // from the record for every binding.
        if (record->key != 0)
        {
            for (std::list<KeyMapGroup*>::iterator groupIt = g_ActiveGroups.begin();
                 groupIt != g_ActiveGroups.end(); ++groupIt)
            {
                KeyMapGroup* const group = *groupIt;
                for (std::list<KeyCmd*>::iterator cmdIt = group->commands.begin();
                     cmdIt != group->commands.end(); ++cmdIt)
                {
                    KeyCmd* const cmd = *cmdIt;
                    unsigned bindIndex = 0;
                    for (; bindIndex < cmd->m_Bindings.size(); ++bindIndex)
                    {
                        KeyBinding const* binding = &cmd->m_Bindings[bindIndex];
                        if ((unsigned)binding->virtualKey != record->key)
                            continue;
                        if (!cmd->BindingMatchesState(binding, record))
                            continue;
                        // Consumed returns at once: the lent modifiers are NOT restored on
                        // this path, as retail.
                        if (DispatchKeyCommand(cmd->m_NicknameID, mode))
                        {
                            return true;
                        }
                    }
                }
            }
        }

        if (restoreModifiers)
            record->modifiers = liveModifiers;
    }

    // A key event for VK_MENU itself is always consumed.
    if (kind == USER_KEY && wparam == VK_MENU)
        return true;
    return false;
}

bool KeyMapRouteMouseEvent(HUDCmdRecord const* event)
{
    // FUN_00577680 (cdecl). Called only by MouseDispatchEvents (FUN_0041ef20) for button and
    // wheel events.
    HUDCmdRecord* const record = HUDCommandRecord();

    unsigned kind = USER_NONE;
    switch ((int)event->key)
    {
    case MOUSE_KEY_WHEEL:
        kind = USER_WHEEL;
        break;
    case MOUSE_KEY_BUTTON7:
        kind = USER_BUTTON7;
        break;
    case MOUSE_KEY_BUTTON6:
        kind = USER_BUTTON6;
        break;
    case MOUSE_KEY_BUTTON5:
        kind = USER_BUTTON5;
        break;
    case MOUSE_KEY_BUTTON4:
        kind = USER_BUTTON4;
        break;
    case MOUSE_KEY_BUTTON3:
        kind = USER_BUTTON3;
        break;
    case MOUSE_KEY_BUTTON2:
        kind = USER_BUTTON2;
        break;
    case MOUSE_KEY_BUTTON1:
        kind = USER_BUTTON1;
        break;
    case MOUSE_KEY_BUTTON0:
        kind = USER_BUTTON0;
        break;
    default:
        break;
    }

    *record = *event;
    record->windowMessage = 0;
    record->wParam = 0;
    record->lParam = 0;

    unsigned modifiers = 0;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
        modifiers = KEY_MOD_SHIFT;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0)
        modifiers = modifiers | KEY_MOD_CONTROL;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0)
        modifiers = modifiers | KEY_MOD_ALT;
    record->modifiers = modifiers;

    if (DispatchKeyCommand(kind, 2))
        return true;

    // Every binding on the key in the active groups dispatches its KeyCmd in mode 2. The
    // record's flags are re-read after every dispatch.
    if (record->key == 0)
        return false;

    for (std::list<KeyMapGroup*>::iterator groupIt = g_ActiveGroups.begin();
         groupIt != g_ActiveGroups.end(); ++groupIt)
    {
        KeyMapGroup* const group = *groupIt;
        for (std::list<KeyCmd*>::iterator cmdIt = group->commands.begin();
             cmdIt != group->commands.end(); ++cmdIt)
        {
            KeyCmd* const cmd = *cmdIt;
            unsigned bindIndex = 0;
            for (; bindIndex < cmd->m_Bindings.size(); ++bindIndex)
            {
                KeyBinding const* binding = &cmd->m_Bindings[bindIndex];
                if ((unsigned)binding->virtualKey != record->key)
                    continue;
                if (!cmd->BindingMatchesState(binding, record))
                    continue;
                if (DispatchKeyCommand(cmd->m_NicknameID, 2))
                    return true;
            }
        }
    }
    return false;
}

bool KeyMapFindActiveBinding(unsigned nicknameID, KeyBindingLookup* out)
{
    // FUN_00577dd0 (cdecl), with FUN_00577d60's per-group walk (index 0) inlined. A command with
    // the id writes Out->NicknameId even when it has no binding. Nothing is null-tested.
    for (std::list<KeyMapGroup*>::iterator groupIt = g_ActiveGroups.begin();
         groupIt != g_ActiveGroups.end(); ++groupIt)
    {
        KeyMapGroup* const group = *groupIt;
        for (std::list<KeyCmd*>::iterator cmdIt = group->commands.begin();
             cmdIt != group->commands.end(); ++cmdIt)
        {
            KeyCmd* const cmd = *cmdIt;
            if (cmd->m_NicknameID != nicknameID)
                continue;
            out->nicknameID = nicknameID;
            if (cmd->m_Bindings.empty())
                continue;

            KeyBinding const& binding = cmd->m_Bindings[0];
            out->virtualKey = binding.virtualKey;
            out->modifiers = binding.modifiers;
            return true;
        }
    }
    return false;
}

bool KeyMapIsCommandHeld(unsigned nicknameID)
{
    // FUN_005784a0. Only the first command with this id is looked at.
    KeyCmd* const cmd = FindKeyCmdByNicknameID(nicknameID);
    if (cmd == nullptr)
        return false;

    unsigned index = 0;
    for (; index < cmd->m_Bindings.size(); ++index)
    {
        KeyBinding const& binding = cmd->m_Bindings[index];

        // Re-read for every binding.
        unsigned modifiers = 0;
        if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
            modifiers = KEY_MOD_SHIFT;
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0)
            modifiers = modifiers | KEY_MOD_CONTROL;
        if ((GetKeyState(VK_MENU) & 0x8000) != 0)
            modifiers = modifiers | KEY_MOD_ALT;
        if ((modifiers & binding.modifiers) != binding.modifiers)
            continue;

        if (binding.virtualKey >= 0)
        {
            if ((GetKeyState(binding.virtualKey) & 0x8000) != 0)
                return true;
            continue;
        }

        // Mouse buttons 0/1/2 -> bits 1/2/4 of DAT_00616850; any other negative key tests
        // mask 0 and never matches.
        unsigned mask = 0;
        if (binding.virtualKey == MOUSE_KEY_BUTTON2)
            mask = 4;
        else if (binding.virtualKey == MOUSE_KEY_BUTTON1)
            mask = 2;
        else if (binding.virtualKey == MOUSE_KEY_BUTTON0)
            mask = 1;
        if ((GetClientMouseButtons() & mask) != 0)
            return true;
    }
    return false;
}

void KeyMapFormatBindingName(KeyBindingLookup const* binding, wchar_t* dest, unsigned destChars)
{
    // FUN_00577f50 -- GetKeyNameTextW with IDS fallbacks, behind a modifier prefix.
    if (binding == nullptr || dest == nullptr || destChars == 0)
        return;
    dest[0] = L'\0';

    unsigned const vk = (unsigned)binding->virtualKey;
    wchar_t keyName[256];
    keyName[0] = L'\0';

    if (vk < 0x101)
    {
        UINT const scan = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
        LONG lParam = (LONG)(scan << 16);
        bool extended = false;
        if (vk == VK_UP || vk == VK_END || vk == VK_HOME || vk == VK_LEFT || vk == VK_RIGHT ||
            vk == VK_DOWN || vk == VK_INSERT || vk == VK_DELETE || vk == VK_PRIOR || vk == VK_NEXT)
            extended = true;

        if (scan != 0)
        {
            if (extended || GetKeyNameTextW(lParam, keyName, 256) == 0)
            {
                lParam |= KF_EXTENDED << 16;
                if (GetKeyNameTextW(lParam, keyName, 256) == 0)
                    keyName[0] = L'\0';
            }
        }
        if (keyName[0] == L'\0')
            GetIDsStringWWithRawFallback(IDS_DASHES, keyName, 256);
    }
    else
    {
        unsigned ids = 0x3ae;
        switch ((int)binding->virtualKey)
        {
        case MOUSE_KEY_WHEEL:
            ids = 0x4ea;
            break;
        case MOUSE_KEY_BUTTON7:
            ids = 0x3ad;
            break;
        case MOUSE_KEY_BUTTON6:
            ids = 0x3ac;
            break;
        case MOUSE_KEY_BUTTON5:
            ids = 0x3ab;
            break;
        case MOUSE_KEY_BUTTON4:
            ids = 0x3aa;
            break;
        case MOUSE_KEY_BUTTON3:
            ids = 0x3a9;
            break;
        case MOUSE_KEY_BUTTON2:
            ids = 0x3a8;
            break;
        case MOUSE_KEY_BUTTON1:
            ids = 0x3a7;
            break;
        case MOUSE_KEY_BUTTON0:
            ids = 0x3a6;
            break;
        default:
            ids = 0x3ae;
            break;
        }
        GetIDsStringWWithRawFallback(ids, keyName, 256);
    }

    if (binding->modifiers == 0)
    {
        wcsncpy(dest, keyName, destChars - 1);
        dest[destChars - 1] = L'\0';
        return;
    }

    // Modifiers first (Shift/Control/Alt), then the key name.
    wchar_t prefix[256];
    prefix[0] = L'\0';
    if ((binding->modifiers & KEY_MOD_SHIFT) != 0)
    {
        size_t const len = wcslen(prefix);
        UINT const scan = MapVirtualKeyA(VK_SHIFT, MAPVK_VK_TO_VSC);
        if (GetKeyNameTextW((LONG)(scan << 16), prefix + len,
                            (int)(256 - len))
            == 0)
            GetIDsStringWWithRawFallback(IDS_SHIFT, prefix + len, (unsigned)(256 - len));
        else
            wcscat(prefix, L" + ");
    }
    if ((binding->modifiers & KEY_MOD_CONTROL) != 0)
    {
        size_t const len = wcslen(prefix);
        UINT const scan = MapVirtualKeyA(VK_CONTROL, MAPVK_VK_TO_VSC);
        if (GetKeyNameTextW((LONG)(scan << 16), prefix + len,
                            (int)(256 - len))
            == 0)
            GetIDsStringWWithRawFallback(IDS_CTRL, prefix + len, (unsigned)(256 - len));
        else
            wcscat(prefix, L" + ");
    }
    if ((binding->modifiers & KEY_MOD_ALT) != 0)
    {
        size_t const len = wcslen(prefix);
        UINT const scan = MapVirtualKeyA(VK_MENU, MAPVK_VK_TO_VSC);
        if (GetKeyNameTextW((LONG)(scan << 16), prefix + len,
                            (int)(256 - len))
            == 0)
            GetIDsStringWWithRawFallback(IDS_ALT, prefix + len, (unsigned)(256 - len));
        else
            wcscat(prefix, L" + ");
    }

    size_t const prefixLen = wcslen(prefix);
    size_t const keyLen = wcslen(keyName);
    if (prefixLen + keyLen < destChars)
    {
        wcscpy(dest, prefix);
        wcscat(dest, keyName);
    }
    else
        GetIDsStringWWithRawFallback(IDS_DASHES, dest, destChars);
}
