// The player's group: the queue of object ids IClientImpl::SendServerMiscObjUpdateFormation
// fills and the HUD target and CHUD_ContactList read as the members of the player's group.
//
// Retail: freelancer.exe, the formation member list.

#pragma once

// clear and push_back on the vector. Only caller:
// IClientImpl::SendServerMiscObjUpdateFormation.
void ClearFormationMembers();
void AddFormationMember(unsigned value);
// size() and bounds-checked at() (0 out of range). The HUD target's formation test reads the
// entries as object ids of the player's group.
unsigned GetFormationMemberCount();
unsigned GetFormationMemberID(unsigned index);
