// The player's group: the queue of object ids IClient slot 120 fills and HUD_Target and
// HUD_ContactList read as the members of the player's group.
//
// Retail: freelancer.exe, FUN_004c5680 / FUN_004c56b0 / FUN_004c5890 / FUN_004c58b0.

#pragma once

// FUN_004c5680 / FUN_004c56b0 -- clear and push_back on the retail dword vector at
// DAT_006728cc..d4. Only caller: IClient slot 120 (LAB_0053e270).
void ClearFormationMembers();
void AddFormationMember(unsigned value);
// FUN_004c5890 / FUN_004c58b0 -- size() and bounds-checked at() (0 out of range). HUD_Target's
// formation test reads the entries as object ids of the player's group.
unsigned GetFormationMemberCount();
unsigned GetFormationMemberID(unsigned index);
