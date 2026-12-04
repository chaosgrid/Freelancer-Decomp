// Reputation reactions to combat: hostility that builds up when a player damages an object,
// the reputation change when a player destroys one, and NPCs turning on the enemies of NPCs
// they like.
//
// Driven by the SpaceSupport controller (TU53); the three reactions are listed below. The
// code and its data are in CombatReputation.cpp.
//
// Retail: Content.dll, TU56 (06f6fd90-06f70dd0).

#pragma once

//   - message 0xd (sub-object damage): a player hitting an object builds up hostility in the
//     attacker slots of the player's ship; past 25 / 50 the victim side is told (message 0x1005
//     to controller 0) and at 50 the victim (and its formation) turn hostile (FUN_06f6ff90);
//   - message 0x39 (object destroyed): the killer player's reputation with the victim's faction
//     changes by that faction's event rate 0 (FUN_06f704a0);
//   - the heartbeat (message 0x20; SpaceSupport 06f5d6c6): NPCs near each player that like a
//     second NPC turn hostile to whoever that NPC is hostile to (FUN_06f70580, message 0x1003
//     to SpaceSupport).
// The TU's data (the scan table DAT_06fd1d58 and DAT_06fd1d50) is private to
// CombatReputation.cpp.

class CContentSpaceObj;          // ContentSpaceObj.h (TU20)
struct ObjectDamagedMessage;       // GameObjectEvents.h (message 0xd)

// FUN_06f6ff90.
void __cdecl HandleDamageReputation(ObjectDamagedMessage const* event);

// FUN_06f70490: a thiscall member of the SpaceSupport controller in retail (this not read).
// FSpaceSupport is private to SpaceSupport.cpp, so the port has it as a free function.
void __cdecl OnDamageReputation(ObjectDamagedMessage const* event);

// FUN_06f704a0: a thiscall member of the SpaceSupport controller in retail (this not read).
// KillerId is the killer (or the top damaging player) chosen by the caller.
void __cdecl ApplyKillReputation(CContentSpaceObj const* ship, unsigned int const* killerID);

// FUN_06f70580: the argument is not read.
void __cdecl UpdateNpcReputations(float unused);

// FUN_06f70480: a tail jump to FUN_06f70580 (called with the heartbeat period DAT_06fce770).
void __cdecl OnHeartbeatReputation(float heartbeatPeriod);
