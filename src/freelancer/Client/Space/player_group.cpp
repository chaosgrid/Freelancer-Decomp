// The retail dword vector behind the player's group: clear, push_back, size and bounds-checked
// at. Declared in player_group.h.
//
// Retail: freelancer.exe, FUN_004c5680 / FUN_004c56b0 / FUN_004c5890 / FUN_004c58b0.

#include "Space/player_group.h"

#include <vector>

namespace
{
    // A std::vector<unsigned>-shaped object (DAT_006728cc..d4) behind a leading flag byte
    // (DAT_006728c8); static init LAB_004c5630, atexit LAB_004c5660. Read by HUD_ContactList and
    // HUD_Target through size() + at(); IClient slot 120 clears and fills it.
    struct FRetailU32QueueStub
    {
        bool bFlag = false;
        std::vector<unsigned> Items;
    };
    FRetailU32QueueStub GRetailU32Queue;
}

// FUN_004c5680 -- clear() without releasing storage.
void RetailU32QueueClear()
{
    GRetailU32Queue.Items.clear();
}

// FUN_004c56b0.
void RetailU32QueuePushBack(unsigned Value)
{
    GRetailU32Queue.Items.push_back(Value);
}

// FUN_004c5890.
unsigned RetailU32QueueSize()
{
    return static_cast<unsigned>(GRetailU32Queue.Items.size());
}

// FUN_004c58b0 -- out of range gives 0. A negative int converts to an unsigned above any size,
// so the one unsigned compare covers retail's two tests.
unsigned RetailU32QueueAt(unsigned Index)
{
    if (Index >= GRetailU32Queue.Items.size())
        return 0;
    return GRetailU32Queue.Items[Index];
}
