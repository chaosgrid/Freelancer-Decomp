// The vector behind the player's group: clear, push_back, size and bounds-checked at. Declared
// in PlayerGroup.h.
//
// Retail: freelancer.exe, the formation member list.

#include "PlayerGroup.h"

#include <vector>

// Types and helpers local to this file.
namespace
{
    // A vector of object ids behind a leading flag byte. Read by CHUD_ContactList and the HUD
    // target through the count and id getters; IClientImpl::SendServerMiscObjUpdateFormation
    // clears and fills it.
    struct FormationMemberList
    {
        bool Flag = false;
        std::vector<unsigned> Items;
    };
    FormationMemberList g_FormationMembers;
} // namespace

// clear() without releasing storage.
// Retail: 0x004c5680
void ClearFormationMembers()
{
    g_FormationMembers.Items.clear();
}

// Retail: 0x004c56b0
void AddFormationMember(unsigned value)
{
    g_FormationMembers.Items.push_back(value);
}

// Retail: 0x004c5890
unsigned GetFormationMemberCount()
{
    return (unsigned)g_FormationMembers.Items.size();
}

// Out of range gives 0. A negative int converts to an unsigned above any size,
// so the one unsigned compare covers the original's two tests.
// Retail: 0x004c58b0
unsigned GetFormationMemberID(unsigned index)
{
    if (index >= g_FormationMembers.Items.size())
        return 0;
    return g_FormationMembers.Items[index];
}
