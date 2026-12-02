// The HUD command and event dispatch: Event::Handler registration, posting and dispatching
// commands, the input focus stack, and routing a command through the in-flight camera.
//
// The ids and declarations are in event_handler.h.
//
// Retail: freelancer.exe, Client\Interface\KeyMap.cpp (HUD / KeyCmd message post and handler
// tree).

#include "Interface/event_handler.h"

#include "Space/client_gameobj.h"
#include "Space/Cameras/space_camera.h"
#include "Space/Cameras/space_camera_game.h"

#include <algorithm>
#include <list>
#include <string.h>
#include <vector>
#include <windows.h>

namespace
{
    // DAT_0067c278 — the seven-dword event record. DAT_0067c280 is its +0x08 (Modifiers) and
    // DAT_0067c290 its +0x18 byte; they are fields of this one record, not separate globals.
    HUDCmdRecord g_HUDCmdRecord = {};

    // DAT_0067c3ac — optional filter when Mode==1 (only matching handler ptr). Set by
    // FUN_00577b40 (HUDPushInputFocus), restored by FUN_00577c30 (HUDPopInputFocus).
    CHUDCmdHandler* g_HUDCmdMode1Filter = nullptr;

    // DAT_0067c3a8 — the filters pushed aside by FUN_00577b40: a 0xc-byte std::list object
    // (allocator byte, head, size) allocated on the first push and freed by FUN_00577c30 as soon
    // as it runs empty.
    std::list<CHUDCmdHandler*>* g_HUDCmdFocusStack = nullptr;

    // DAT_0067c26c (allocator byte) / DAT_0067c270 (sentinel) / DAT_0067c274 (count) — the
    // cancel stack: handlers that FUN_00576360 pushed to receive USER_CANCEL (0xf) in mode 1.
    // Retail builds the list in the static initializer LAB_00576250 and frees it in the atexit
    // LAB_00576290, which also zeroes the count, so a handler destroyed later at exit finds
    // FUN_005762f0's count test at 0 and touches nothing. The port keeps that shape: the node
    // list lives behind a pointer and HUDCmdCancelStackLifetime plays both thunks.
    std::list<CHUDCmdHandler*>* g_HUDCmdCancelNodes = nullptr;
    int g_HUDCmdCancelCount = 0;

    struct HUDCmdCancelStackLifetime
    {
        HUDCmdCancelStackLifetime()
        {
            // LAB_00576250: empty sentinel into DAT_0067c270, DAT_0067c274 = 0.
            g_HUDCmdCancelNodes = new std::list<CHUDCmdHandler*>();
            g_HUDCmdCancelCount = 0;
        }
        ~HUDCmdCancelStackLifetime()
        {
            // LAB_00576290: free every node and the sentinel, zero both globals.
            delete g_HUDCmdCancelNodes;
            g_HUDCmdCancelNodes = nullptr;
            g_HUDCmdCancelCount = 0;
        }
    };
    HUDCmdCancelStackLifetime g_HUDCmdCancelStackLifetime;

    // DAT_0067c3a4 — multimap MsgId → Handler* (retail VC6 _Tree with the _Multi byte set at
    // +0xc by FUN_00575e00; port: vector kept sorted by MsgId, equal ids in insertion order).
    struct HUDCmdRegEntry
    {
        unsigned msgID;
        CHUDCmdHandler* handler;
    };

    // Retail's DAT_0067c3a4 is a pointer to a tree allocated on the first insert (FUN_00575e00),
    // so handlers can register from static constructors in any translation unit (the Win3D input
    // handler does, from LAB_0059d060). The port keeps that shape: a pointer, zero before any
    // dynamic initializer runs, allocated on first use, and freed again (pointer zeroed) when the
    // last registration goes (FUN_00576190 / FUN_00576010 tail).
    std::vector<HUDCmdRegEntry>* g_HUDCmdRegistryPtr = nullptr;

    void EnsureHUDCmdRegistry()
    {
        // FUN_00575e00's lazy header allocation.
        if (g_HUDCmdRegistryPtr == nullptr)
            g_HUDCmdRegistryPtr = new std::vector<HUDCmdRegEntry>();
    }

    // FUN_00576190 body, also inlined as the middle of FUN_00576010: erase every node whose
    // +0x10 is Handler, then free the tree when it is empty.
    void EraseAllRegistrations(CHUDCmdHandler* handler)
    {
        if (g_HUDCmdRegistryPtr == nullptr)
            return;
        std::vector<HUDCmdRegEntry>& registry = *g_HUDCmdRegistryPtr;
        std::vector<HUDCmdRegEntry>::iterator it = registry.begin();
        while (it != registry.end())
        {
            if (it->handler == handler)
                it = registry.erase(it);
            else
                ++it;
        }
        // An empty tree is freed and DAT_0067c3a4 zeroed.
        if (registry.empty())
        {
            delete g_HUDCmdRegistryPtr;
            g_HUDCmdRegistryPtr = nullptr;
        }
    }
}

// FUN_005760d0 — register Handler for MsgId into DAT_0067c3a4 multimap (after existing entries
// with the same id; duplicates allowed).
void CEventHandler::RegisterEvent(unsigned msgID)
{
    // FUN_005760d0 → FUN_00575e00: multimap insert. An equal key goes right, so the new entry
    // lands after every existing entry with the same id. The _Multi byte skips the duplicate
    // check: the same handler may be registered twice for one id.
    EnsureHUDCmdRegistry();

    HUDCmdRegEntry entry;
    entry.msgID = msgID;
    entry.handler = this;

    std::vector<HUDCmdRegEntry>& registry = *g_HUDCmdRegistryPtr;
    std::vector<HUDCmdRegEntry>::iterator it = registry.begin();
    while (it != registry.end() && (int)it->msgID <= (int)msgID)
        ++it;
    registry.insert(it, entry);
}

// FUN_005760f0 — erase Handler's entries for one MsgId (the tree is kept even if it empties).
void CEventHandler::UnregisterEvent(unsigned msgID)
{
    // FUN_005760f0: erase the nodes of equal_range(MsgId) whose +0x10 is this handler. The tree
    // is not freed here even when it empties.
    if (g_HUDCmdRegistryPtr == nullptr)
        return;
    std::vector<HUDCmdRegEntry>& registry = *g_HUDCmdRegistryPtr;
    std::vector<HUDCmdRegEntry>::iterator it = registry.begin();
    while (it != registry.end())
    {
        if (it->msgID == msgID && it->handler == this)
            it = registry.erase(it);
        else
            ++it;
    }
}

// FUN_00576190 — erase every entry whose handler == Handler; free the tree once it is empty.
void CEventHandler::UnregisterAllEvents()
{
    // FUN_00576190.
    EraseAllRegistrations(this);
}

void CEventHandler::RemoveCancelHandler(int skip)
{
    // FUN_005762f0.
    if (g_HUDCmdCancelCount == 0)
        return;
    if (g_HUDCmdCancelNodes->empty())
        return;
    // Skip the first Skip nodes holding Handler, unlink every later one.
    std::list<CHUDCmdHandler*>::iterator it = g_HUDCmdCancelNodes->begin();
    while (it != g_HUDCmdCancelNodes->end())
    {
        if (*it == this)
        {
            if (skip != 0)
            {
                skip = skip - 1;
                ++it;
                continue;
            }
            it = g_HUDCmdCancelNodes->erase(it);
            g_HUDCmdCancelCount = g_HUDCmdCancelCount - 1;
            continue;
        }
        ++it;
    }
}

void CEventHandler::PushCancelHandler(int skip)
{
    // FUN_00576360.
    RemoveCancelHandler(skip);
    g_HUDCmdCancelNodes->push_back(this);
    g_HUDCmdCancelCount = g_HUDCmdCancelCount + 1;
}

CEventHandler::~CEventHandler()
{
    // FUN_00576010 — the Event::Handler base destructor (vptr 005cbed8); FUN_00576190's erase is
    // inlined.
    HUDPopInputFocus(this);
    EraseAllRegistrations(this);
    RemoveCancelHandler(0);
}

int HUDDispatchCommand(unsigned msgID, int mode)
{
    // FUN_00576410. No tree -> false, before the record is touched.
    if (g_HUDCmdRegistryPtr == nullptr)
        return 0;
    std::vector<HUDCmdRegEntry>& registry = *g_HUDCmdRegistryPtr;

    g_HUDCmdRecord.msgID = msgID;

    // equal_range on MsgId, with the Mode 1 filter DAT_0067c3ac. The handlers go into a
    // 32-slot stack buffer with no bound check, as in retail (never more than 32 per id).
    CHUDCmdHandler* collected[32];
    int count = 0;
    for (size_t index = 0; index < registry.size(); ++index)
    {
        HUDCmdRegEntry const& entry = registry[index];
        if (entry.msgID != msgID)
            continue;
        if (mode == 1 && g_HUDCmdMode1Filter != nullptr &&
            entry.handler != g_HUDCmdMode1Filter)
            continue;
        collected[count] = entry.handler;
        count = count + 1;
    }

    // Called in reverse order; non-zero consumes.
    for (int index = count - 1; index >= 0; --index)
    {
        CHUDCmdHandler* handler = collected[index];
        bool const handled = handler->OnEvent(msgID);
        if (handled != 0)
            return 1;
    }

    // Mode 1, USER_CANCEL (0xf), a key-down event and a non-empty cancel stack (DAT_0067c274).
    if (mode != 1 || msgID != USER_CANCEL)
        return 0;
    if (g_HUDCmdRecord.keyDown == 0)
        return 0;
    if (g_HUDCmdCancelCount <= 0)
        return 0;

    // The last pushed handler is unlinked and called with 0x10; its answer is ignored and the
    // event counts as consumed.
    CHUDCmdHandler* const cancelled = g_HUDCmdCancelNodes->back();
    g_HUDCmdCancelNodes->pop_back();
    g_HUDCmdCancelCount = g_HUDCmdCancelCount - 1;
    cancelled->OnEvent(USER_STACKABLE_CANCEL);
    return 1;
}

int HUDPostCommand(unsigned msgID, int skipMods)
{
    // FUN_005763b0, tail-jumping FUN_00576410(msgId, 0).
    if (skipMods == 0)
    {
        memset(&g_HUDCmdRecord, 0, sizeof(g_HUDCmdRecord));

        unsigned mods = 0;
        if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
            mods = mods | 1;
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0)
            mods = mods | 4;
        if ((GetKeyState(VK_MENU) & 0x8000) != 0)
            mods = mods | 0x10;

        g_HUDCmdRecord.modifiers = mods;
        g_HUDCmdRecord.keyDown = 1;
    }

    return HUDDispatchCommand(msgID, 0);
}

void HUDPushInputFocus(CHUDCmdHandler* handler)
{
    // FUN_00577b40.
    if (g_HUDCmdMode1Filter != nullptr)
    {
        // The stack object is allocated on first use.
        if (g_HUDCmdFocusStack == nullptr)
            g_HUDCmdFocusStack = new std::list<CHUDCmdHandler*>();
        g_HUDCmdFocusStack->push_back(g_HUDCmdMode1Filter);
    }
    g_HUDCmdMode1Filter = handler;
}

void HUDPopInputFocus(CHUDCmdHandler* handler)
{
    // FUN_00577c30.
    if (g_HUDCmdMode1Filter == handler)
    {
        if (g_HUDCmdFocusStack == nullptr)
        {
            g_HUDCmdMode1Filter = nullptr;
            return;
        }
        // The last pushed filter comes back.
        g_HUDCmdMode1Filter = g_HUDCmdFocusStack->back();
        g_HUDCmdFocusStack->pop_back();
    }
    else
    {
        // Not the active filter: unlink the first stacked node holding it, if any.
        if (g_HUDCmdFocusStack == nullptr)
            return;
        std::list<CHUDCmdHandler*>::iterator it = g_HUDCmdFocusStack->begin();
        for (; it != g_HUDCmdFocusStack->end(); ++it)
        {
            if (*it == handler)
            {
                g_HUDCmdFocusStack->erase(it);
                break;
            }
        }
    }

    // An empty stack is freed and the pointer cleared.
    if (g_HUDCmdFocusStack != nullptr && g_HUDCmdFocusStack->empty())
    {
        delete g_HUDCmdFocusStack;
        g_HUDCmdFocusStack = nullptr;
    }
}

CHUDCmdHandler* HUDGetInputFocus()
{
    // FUN_00577d50.
    return g_HUDCmdMode1Filter;
}

HUDCmdRecord* HUDCommandRecord()
{
    // FUN_00576240.
    return &g_HUDCmdRecord;
}

bool SpaceSendCommand(SpaceCommand* command)
{
    // FUN_0054bcb0. DAT_00678ba0 is the "controller exists" byte.
    if (!IsSpaceCameraControllerReady())
        return false;

    // DAT_00679738 is re-read before every use, as retail does.
    CGameCamera* camera = GetActiveSpaceCamera();
    if (camera != nullptr)
    {
        // Slot 0x70; the result is ignored, but a record whose id it cleared to 0 is consumed.
        camera->HandleCommand70(command);
        if (command->id == 0)
            return true;

        // Slot 0x74; non-zero consumes the record.
        camera = GetActiveSpaceCamera();
        if (camera->HandleCommand74(command) != 0)
            return true;

        camera = GetActiveSpaceCamera();
    }

    // Ids up to 0xe stop here, unconsumed.
    if (command->id <= (int)USER_EVENTS)
        return false;

    if (camera == nullptr)
        return true;

    // The camera's watched object, when it is a ship (m_ManagerKind 1), gets the record through
    // its slot 115 (+0x1cc; the ship's FUN_00544d70 over EquippedObj's FUN_00534460), result
    // ignored. SpaceCommand here is CliEquipFirePacket on the object side.
    CGameCamera* const gameCamera = camera;
    unsigned char* const held = const_cast<unsigned char*>(
        reinterpret_cast<unsigned char const*>(gameCamera->m_Watched.Target()));
    if (held == nullptr)
        return true;

    CClientGameobj* const object = reinterpret_cast<CClientGameobj*>(held - 8);
    // m_ManagerKind 1 is the ship bucket: the object is an CClientShipGameobj, whose
    // slot 115 is CClientEquippedObj::HandleEquipMsg (overridden by the ship).
    if (object != nullptr && object->m_ManagerKind == ClientGameobjKind::SHIP)
        static_cast<CClientShipGameobj*>(object)->HandleEquipMsg(
            reinterpret_cast<CliEquipFirePacket const*>(command));

    // Every path past the id test answers true.
    return true;
}
