// The BasePop controller's entry point that BaseSupport uses.
//
// The controller is implemented in BasePop.cpp.
//
// Retail: Content.dll.

#pragma once

// True when the BasePop instance (DAT_06fcef08) tracks room NPCs for this
// player. Retail caller: BaseSupport.
bool __cdecl BasePopHasPlayer(unsigned int playerID);
