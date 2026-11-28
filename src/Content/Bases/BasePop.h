// The BasePop controller's entry point that BaseSupport uses.
//
// The controller is implemented in BasePop.cpp.
//
// Retail: Content.dll, TU18 (06eb2670-06eb3ec0).

#pragma once

// FUN_06eb3390: true when the BasePop instance (DAT_06fcef08) tracks room NPCs for this
// player. Retail caller: BaseSupport.
bool __cdecl BasePopHasPlayer(unsigned int PlayerId);
