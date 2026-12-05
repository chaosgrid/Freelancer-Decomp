// The retail dword vector behind the player's group: clear, push_back, size and bounds-checked
// at. Declared in PlayerGroup.h.
//
// Retail: freelancer.exe, FUN_004c5680 / FUN_004c56b0 / FUN_004c5890 / FUN_004c58b0.

#include "PlayerGroup.h"

#include <vector>

// Types and helpers local to this file.
namespace
{
    // A std::vector<unsigned>-shaped object (DAT_006728cc..d4) behind a leading flag byte
    // (DAT_006728c8); static init LAB_004c5630, atexit LAB_004c5660. Read by HUD_ContactList and
    // HUD_Target through size() + at(); IClient slot 120 clears and fills it.
    struct RetailU32QueueStub
    {
        bool flag = false;
        std::vector<unsigned> items;
    };
    RetailU32QueueStub g_RetailU32Queue;
} // namespace

// FUN_004c5680 -- clear() without releasing storage.
void RetailU32QueueClear()
{
    g_RetailU32Queue.items.clear();
}

// FUN_004c56b0.
void RetailU32QueuePushBack(unsigned value)
{
    g_RetailU32Queue.items.push_back(value);
}

// FUN_004c5890.
unsigned RetailU32QueueSize()
{
    return (unsigned)g_RetailU32Queue.items.size();
}

// FUN_004c58b0 -- out of range gives 0. A negative int converts to an unsigned above any size,
// so the one unsigned compare covers retail's two tests.
unsigned RetailU32QueueAt(unsigned index)
{
    if (index >= g_RetailU32Queue.items.size())
        return 0;
    return g_RetailU32Queue.items[index];
}
