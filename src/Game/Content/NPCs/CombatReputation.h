// Reputation reactions to combat: hostility that builds up when a player damages an object,
// the reputation change when a player destroys one, and NPCs turning on the enemies of NPCs
// they like.
//
// Driven by the SpaceSupport controller; the three reactions are listed below. The code and
// its data are in CombatReputation.cpp.
//
// Retail: Content.dll.

#pragma once

//   - sub-object damage: a player hitting an object builds up hostility in the attacker slots
//     of the player's ship; past 25 / 50 the victim side is told (DAMAGE_REPUTATION to
//     controller 0) and at 50 the victim (and its formation) turn hostile
//     (HandleDamageReputation);
//   - object destroyed: the killer player's reputation with the victim's faction changes by
//     that faction's event rate 0 (ApplyKillReputation);
//   - the heartbeat: NPCs near each player that like a second NPC turn hostile to whoever that
//     NPC is hostile to (UpdateNpcReputations, NPC_TURNED_HOSTILE to SpaceSupport).
// The scan table and the attitude it sets are private to CombatReputation.cpp.

class CContentSpaceObj;          // ContentSpaceObj.h
struct ObjectDamagedMessage;       // GameObjectEvents.h

void __cdecl HandleDamageReputation(ObjectDamagedMessage const* event);

// In the original a member of the SpaceSupport controller that does not use the controller.
// FSpaceSupport is private to SpaceSupport.cpp, so here it is a free function.
void __cdecl OnDamageReputation(ObjectDamagedMessage const* event);

// In the original a member of the SpaceSupport controller that does not use the controller.
// killerID is the killer (or the top damaging player) chosen by the caller.
void __cdecl ApplyKillReputation(CContentSpaceObj const* ship, unsigned int const* killerID);

// The argument is not read.
void __cdecl UpdateNpcReputations(float unused);

// Calls UpdateNpcReputations with the heartbeat period.
void __cdecl OnHeartbeatReputation(float heartbeatPeriod);
