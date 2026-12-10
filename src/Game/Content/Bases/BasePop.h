// The BasePop controller's entry point that BaseSupport uses.
//
// The controller is implemented in BasePop.cpp.
//
// Retail: Content.dll.

#pragma once

// True when the BasePop instance tracks room NPCs for this player. Caller: BaseSupport.
bool __cdecl BasePopHasPlayer(unsigned int playerID);
