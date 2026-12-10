// The HUD command and event dispatch: CEventHandler registration, posting and dispatching
// commands and the input focus stack.
//
// The ids and declarations are in EventHandler.h.
//
// Retail: freelancer.exe, Client\Interface\KeyMap.cpp (HUD / KeyCmd message post and handler
// tree).

#include "EventHandler.h"


#include <algorithm>
#include <list>
#include <string.h>
#include <vector>
#include <windows.h>

// Types and helpers local to this file.
namespace
{
    // The record of the event being dispatched.
    HUDCmdRecord g_HUDCmdRecord = {};

    // The optional filter for mode 1 (only the matching handler is called). Set by
    // HUDPushInputFocus, restored by HUDPopInputFocus.
    CEventHandler* g_HUDCmdMode1Filter = nullptr;

    // The filters pushed aside by HUDPushInputFocus: a list allocated on the first push and
    // freed by HUDPopInputFocus as soon as it runs empty.
    std::list<CEventHandler*>* g_HUDCmdFocusStack = nullptr;

    // The cancel stack: handlers that PushCancelHandler pushed to receive USER_CANCEL in mode 1.
    // The list is built at static initialization and freed at exit, which also zeroes the
    // count, so a handler destroyed later at exit finds RemoveCancelHandler's count test at 0
    // and touches nothing. That is why the node list lives behind a pointer and
    // HUDCmdCancelStackLifetime builds and frees it.
    std::list<CEventHandler*>* g_HUDCmdCancelNodes = nullptr;
    int g_HUDCmdCancelCount = 0;

    struct HUDCmdCancelStackLifetime
    {
        HUDCmdCancelStackLifetime()
        {
            // An empty list, count 0.
            g_HUDCmdCancelNodes = new std::list<CEventHandler*>();
            g_HUDCmdCancelCount = 0;
        }
        ~HUDCmdCancelStackLifetime()
        {
            // Free every node, zero both globals.
            delete g_HUDCmdCancelNodes;
            g_HUDCmdCancelNodes = nullptr;
            g_HUDCmdCancelCount = 0;
        }
    };
    HUDCmdCancelStackLifetime g_HUDCmdCancelStackLifetime;

    // Multimap msgID -> handler: a vector kept sorted by msgID, equal ids in insertion order.
    struct HUDCmdRegEntry
    {
        unsigned MsgID;
        CEventHandler* Handler;
    };

    // A pointer to a registry allocated on the first insert, so handlers can register from
    // static constructors in any translation unit (the Win3D input handler does). It is zero
    // before any dynamic initializer runs, allocated on first use, and freed again (pointer
    // zeroed) when the last registration goes (UnregisterAllEvents / the destructor).
    std::vector<HUDCmdRegEntry>* g_HUDCmdRegistryPtr = nullptr;

    void EnsureHUDCmdRegistry()
    {
        // The lazy allocation on first insert.
        if (g_HUDCmdRegistryPtr == nullptr)
            g_HUDCmdRegistryPtr = new std::vector<HUDCmdRegEntry>();
    }

    // UnregisterAllEvents and the destructor share it: erase every entry whose handler is
    // handler, then free the registry when it is empty.
    void EraseAllRegistrations(CEventHandler* handler)
    {
        if (g_HUDCmdRegistryPtr == nullptr)
            return;
        std::vector<HUDCmdRegEntry>& registry = *g_HUDCmdRegistryPtr;
        std::vector<HUDCmdRegEntry>::iterator it = registry.begin();
        while (it != registry.end())
        {
            if (it->Handler == handler)
                it = registry.erase(it);
            else
                ++it;
        }
        // An empty registry is freed and the pointer zeroed.
        if (registry.empty())
        {
            delete g_HUDCmdRegistryPtr;
            g_HUDCmdRegistryPtr = nullptr;
        }
    }
} // namespace

// Register this handler for msgID (after existing entries with the same id; duplicates
// allowed).
// Retail: 0x005760d0
void CEventHandler::RegisterEvent(unsigned msgID)
{
    // Multimap insert. An equal key goes right, so the new entry lands after every existing
    // entry with the same id. There is no duplicate check: the same handler may be registered
    // twice for one id.
    EnsureHUDCmdRegistry();

    HUDCmdRegEntry entry;
    entry.MsgID = msgID;
    entry.Handler = this;

    std::vector<HUDCmdRegEntry>& registry = *g_HUDCmdRegistryPtr;
    std::vector<HUDCmdRegEntry>::iterator it = registry.begin();
    while (it != registry.end() && (int)it->MsgID <= (int)msgID)
        ++it;
    registry.insert(it, entry);
}

// Erase this handler's entries for one msgID (the registry is kept even if it empties).
// Retail: 0x005760f0
void CEventHandler::UnregisterEvent(unsigned msgID)
{
    // Erase the entries for msgID whose handler is this one. The registry is not freed here
    // even when it empties.
    if (g_HUDCmdRegistryPtr == nullptr)
        return;
    std::vector<HUDCmdRegEntry>& registry = *g_HUDCmdRegistryPtr;
    std::vector<HUDCmdRegEntry>::iterator it = registry.begin();
    while (it != registry.end())
    {
        if (it->MsgID == msgID && it->Handler == this)
            it = registry.erase(it);
        else
            ++it;
    }
}

// Erase every entry whose handler is this one; free the registry once it is empty.
// Retail: 0x00576190
void CEventHandler::UnregisterAllEvents()
{
    EraseAllRegistrations(this);
}

// Retail: 0x005762f0
void CEventHandler::RemoveCancelHandler(int skip)
{
    if (g_HUDCmdCancelCount == 0)
        return;
    if (g_HUDCmdCancelNodes->empty())
        return;
    // Skip the first skip nodes holding this handler, unlink every later one.
    std::list<CEventHandler*>::iterator it = g_HUDCmdCancelNodes->begin();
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

// Retail: 0x00576360
void CEventHandler::PushCancelHandler(int skip)
{
    RemoveCancelHandler(skip);
    g_HUDCmdCancelNodes->push_back(this);
    g_HUDCmdCancelCount = g_HUDCmdCancelCount + 1;
}

// Retail: 0x00576010
CEventHandler::~CEventHandler()
{
    HUDPopInputFocus(this);
    EraseAllRegistrations(this);
    RemoveCancelHandler(0);
}

// Retail: 0x00576410
int HUDDispatchCommand(unsigned msgID, int mode)
{
    // No registry -> false, before the record is touched.
    if (g_HUDCmdRegistryPtr == nullptr)
        return 0;
    std::vector<HUDCmdRegEntry>& registry = *g_HUDCmdRegistryPtr;

    g_HUDCmdRecord.MsgID = msgID;

    // equal_range on msgID, with the mode-1 filter. The handlers go into a 32-slot stack
    // buffer with no bound check, as in the original (never more than 32 per id).
    CEventHandler* collected[32];
    int count = 0;
    for (size_t index = 0; index < registry.size(); ++index)
    {
        HUDCmdRegEntry const& entry = registry[index];
        if (entry.MsgID != msgID)
            continue;
        if (mode == 1 && g_HUDCmdMode1Filter != nullptr &&
            entry.Handler != g_HUDCmdMode1Filter)
            continue;
        collected[count] = entry.Handler;
        count = count + 1;
    }

    // Called in reverse order; non-zero consumes.
    for (int index = count - 1; index >= 0; --index)
    {
        CEventHandler* handler = collected[index];
        bool const handled = handler->OnEvent(msgID);
        if (handled != 0)
            return 1;
    }

    // Mode 1, USER_CANCEL, a key-down event and a non-empty cancel stack.
    if (mode != 1 || msgID != USER_CANCEL)
        return 0;
    if (g_HUDCmdRecord.KeyDown == 0)
        return 0;
    if (g_HUDCmdCancelCount <= 0)
        return 0;

    // The last pushed handler is unlinked and called with USER_STACKABLE_CANCEL; its answer is ignored and the
    // event counts as consumed.
    CEventHandler* const cancelled = g_HUDCmdCancelNodes->back();
    g_HUDCmdCancelNodes->pop_back();
    g_HUDCmdCancelCount = g_HUDCmdCancelCount - 1;
    cancelled->OnEvent(USER_STACKABLE_CANCEL);
    return 1;
}

// Retail: 0x005763b0
int HUDPostCommand(unsigned msgID, int skipMods)
{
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

        g_HUDCmdRecord.Modifiers = mods;
        g_HUDCmdRecord.KeyDown = 1;
    }

    return HUDDispatchCommand(msgID, 0);
}

// Retail: 0x00577b40
void HUDPushInputFocus(CEventHandler* handler)
{
    if (g_HUDCmdMode1Filter != nullptr)
    {
        // The stack object is allocated on first use.
        if (g_HUDCmdFocusStack == nullptr)
            g_HUDCmdFocusStack = new std::list<CEventHandler*>();
        g_HUDCmdFocusStack->push_back(g_HUDCmdMode1Filter);
    }
    g_HUDCmdMode1Filter = handler;
}

// Retail: 0x00577c30
void HUDPopInputFocus(CEventHandler* handler)
{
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
        std::list<CEventHandler*>::iterator it = g_HUDCmdFocusStack->begin();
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

// Retail: 0x00577d50
CEventHandler* HUDGetInputFocus()
{
    return g_HUDCmdMode1Filter;
}

// Retail: 0x00576240
HUDCmdRecord* HUDCommandRecord()
{
    return &g_HUDCmdRecord;
}

