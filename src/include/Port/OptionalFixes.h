// Switches for the optional fixes: corrections of retail defects that the player can see.
//
// A retail defect whose correction visibly changes how the stock game looks or plays is not
// corrected by default: a normal build is the retail-faithful game. Each such fix sits behind
// one FL_FIX_... macro that is 0 unless it is switched on, one by one with /DFL_FIX_NAME=1 on the
// compiler command line (MSVC also reads /D options from the CL environment variable) or all at
// once with /DFL_OPTIONAL_FIXES_ALL (or =1; =0 leaves them off, as an unset macro does). The code
// tests the macro with #if at the place of the fix and keeps retail's code in the #else branch.
//
// Port-only: no retail counterpart; with every macro off the code is retail's.

#pragma once

#if defined(FL_OPTIONAL_FIXES_ALL) && FL_OPTIONAL_FIXES_ALL
#define FL_OPTIONAL_FIXES_DEFAULT 1
#else
#define FL_OPTIONAL_FIXES_DEFAULT 0
#endif

// Jump tunnel blue colour. Retail samples the red offset curve a second time for the blue channel
// of every tunnel vertex (FGateTunnel::EmitLayer, FUN_004ffe50, 0x00500515 / 0x005005a0) and
// never reads the blue curve that min_rgb / max_rgb blue of gate_tunnel.ini build, so the blue
// range of a tunnel has no effect. The fix samples the blue curve. For the player: the only
// tunnel the stock game shows (gate_tunnel_bretonia, every jump gate and hole; blue offset 30 to
// 100 of 255, layer blues 200 and 255, brightness factor 0.5 to 1.0, the sum capped at 255) gets
// its blue walls brighter: the inner layer by 15 to 50% (one third at the middle of the offset
// range) where the cap is not reached, at most 27% where it is; the outer layer, whose blue is
// already 255, only where the brightness factor is below 1, by up to 12 to 39%, shrinking to
// nothing as the factor approaches 1. The blue also varies along the tunnel; red and green do
// not change. Code:
// src/freelancer/Client/Space/Effects/gate_tunnel.cpp, FGateTunnel::EmitLayer.
#ifndef FL_FIX_GATE_TUNNEL_BLUE
#define FL_FIX_GATE_TUNNEL_BLUE FL_OPTIONAL_FIXES_DEFAULT
#endif

// Star zone occlusion fade keys. Retail stores zone_occlusion_fade_in / _out of stararch.ini into
// the intensity fade fields (FStarSphere::Load, 0x00511381 / 0x005113b7) and tests the zone
// fields for 0, so the zone fades keep their default of 2 s and the intensity fades take the
// zone keys' values. The fix stores the keys into the zone occlusion fields. For the player: 36 of
// the 38 stock stars (every system's sun but two) change twice. The lens flare follows an object
// that passes in front of the sun at once instead of about a second after the corona, and the
// glare fades out and back in 1 s instead of 2 s when the player uses a trade lane or looks
// through a nebula or asteroid field. Code:
// src/freelancer/Client/Space/Environment/star_sphere.cpp, FStarSphere::Load.
#ifndef FL_FIX_STAR_ZONE_FADE_KEYS
#define FL_FIX_STAR_ZONE_FADE_KEYS FL_OPTIONAL_FIXES_DEFAULT
#endif

// NPC loot scan. Retail (LootBehavior's scan, FUN_062ce870) ends the whole scan at the first
// crate its pilot does not want or cannot take (a tractor-proof crate, a commodity for a pilot
// that wants only potions, a nanobot or battery crate for one that wants only commodities, a
// crate outside the pilot's scan_for_cargo list, an empty one: the jumps to 062ceb0f), so every
// crate after it in the scanner's list is ignored; only a non-loot object or a crate another
// looter has claimed is skipped. The fix skips just the unwanted crate and goes on. For the
// player: NPCs with a tractor beam (patrols, traders, bounty hunters, scavengers) collect every
// wanted crate in scanner range, nearest first, where retail leaves a part of them floating
// whenever an unwanted crate (also a mission's tractor-proof loot) comes first in the list; the
// player loses more dropped loot to NPCs, and more NPCs break off to tractor after a fight.
// Code: src/Common/AI/Behaviors/common_lootbehavior.cpp, LootBehavior::AcquireLootTarget.
#ifndef FL_FIX_NPC_LOOT_SCAN
#define FL_FIX_NPC_LOOT_SCAN FL_OPTIONAL_FIXES_DEFAULT
#endif

// Turret aligned test. A turret joint with no limit (a range of 2 pi or more: the yaw joint of
// most heavy ship and station turrets) takes the shorter way round, but retail's "is the gun
// pointing at the target" test folds the angle difference above pi to pi - delta, which is
// negative and passes every "within angle" check (CEGun::CanSeeTargetObject, the lock timer of
// CEGun::Update, FUN_06297560; .text:06298611). While the target and the turret's aim sit on
// opposite sides of the turret's rear seam (where the joint angle wraps from pi to -pi), the
// test says "aligned" for every error below 180 degrees, not only below the tolerance. The fix
// folds to 2 pi - delta, the real short-way error. For the player: an NPC turret with such a
// joint that has to swing round to follow a target crossing behind its mount no longer counts
// as pointing at it (the AI fire control asks with a tolerance of 3 degrees for guns, and for
// missiles with the wide cone angle, about 5.6 degrees, or the personality's missile launch cone
// angle) until its barrel is within the tolerance. The gun's own fire check (CEGun::CanFire,
// the muzzle cone MUZZLE_CONE_ANGLE of constants.ini, 40 degrees in the stock game) applies in
// both cases, so retail's early shots are those that fall inside that cone. The missile lock
// timer in CEGun::Update uses the same test and stops counting while the barrel is misaligned;
// it runs for every gun with a lock target, on the client for the player's own guns as well
// (whether a stock player turret has an unlimited joint was not checked). Slightly less
// incoming fire from freighter, battleship and dreadnought turrets when the player circles
// behind them.
// Code: src/Common/Equipment/common_cegun.cpp, JointAbsDelta.
#ifndef FL_FIX_TURRET_ALIGNED_TEST
#define FL_FIX_TURRET_ALIGNED_TEST FL_OPTIONAL_FIXES_DEFAULT
#endif

// Colour ramp weight of effect appearances. A "ramp of colour ramps" (outer keys by the effect's
// outer time, each key a colour ramp over the particle's age) blends its two neighbouring outer
// keys in retail with the particle's age instead of the position of the outer time between the
// keys, from the later key towards the earlier one, and without the key's interpolation mode
// (FxRampColorRamp::EvalPacked, FUN_06241320, 0x06241320..0x0624143b; the sibling EvalRgb, used
// by the beam appearance, weights by the segment position with the mode's easing). The fix uses
// the eased segment weight from the earlier key to the later one, as EvalRgb does. Only a ramp
// with two or more outer keys and an outer time strictly between the first and the last differs.
// For the player: one stock effect, the engine glow of the Kusari battleship engine
// (gf_ku_largeengine03innerglow, used by the Kusari battleships: mission 9 and the docking
// battleships). From about 1% to 80% throttle each puff starts white and turns orange as it ages,
// whatever the throttle; with the fix every puff has one colour set by the throttle, orange at
// 0%, pale peach at half throttle, white from 81%. Other stock effects have one outer key and
// look the same. Code: src/alchemy/alchemy_ramp.cpp, FRampColorRamp::EvalPacked.
#ifndef FL_FIX_FX_COLOR_RAMP_WEIGHT
#define FL_FIX_FX_COLOR_RAMP_WEIGHT FL_OPTIONAL_FIXES_DEFAULT
#endif

// Animated transform channel flags. FxAnimatedTransform::UpdateChannelFlags (FUN_06243850,
// 0x06243892..0x06243935) decides per channel whether the transform is still the default; its
// loop counts the channel's outer keys but passes index 0 to GetKeyValue every time
// (0x062438a7: the index register is never advanced), so only the first key of each channel is
// examined and a channel whose first key is default is taken as default whatever its later keys
// say. The fix examines every key. For the player: four smoke-cone emitters of the Rheinland
// capital-ship engines (gf_rh_largeengine01..03; the engines of the Rheinland gunboat, cruiser
// and battleship) have a first key at the default and a second key that moves the emitter 10 m
// along its Z axis with the throttle. Retail keeps the emitter at the nozzle; with the fix it
// shifts from 0 m at idle by about 1.3 m at 25%, 4.3 m at 50% and 9.7 m at full throttle, so
// the smoke starts a little behind the ship at speed. Code: src/alchemy/alchemy_ramp.cpp,
// FFxAnimatedTransform::UpdateChannelFlags.
#ifndef FL_FIX_FX_ANIMATED_TRANSFORM_KEYS
#define FL_FIX_FX_ANIMATED_TRANSFORM_KEYS FL_OPTIONAL_FIXES_DEFAULT
#endif

// NPC attack candidate that slides into a removed slot. When an NPC picks its target among
// several candidates (TargetManager::SelectAttackCandidate, FUN_062ee600), a player ship whose
// targeted-enemy count is above the clamp maximum is dropped from the candidate array by
// shifting the later candidates down one slot, and retail then steps the index forward
// (062ee8a5) without looking at the candidate that moved into the slot: it escapes both the
// clamp test and the minimum test. The fix examines it. Single player is unchanged (one player
// ship); the change shows only in multiplayer with several players, on the server, where the AI
// runs. For the player: when the player listed after an over-clamp player has 0 to 1 attackers
// (below the clamp minimum, default 2) he is picked outright, and when he has 3 or more (above
// the clamp maximum, default 2) he is dropped as well; retail leaves him in the pool in both
// cases, unexamined. Attackers spread slightly more evenly between the players. A player above
// the clamp maximum is dropped only while at least two candidates remain; when he is the only
// one left he is kept and the "kept" flag (+0x68) is set, in retail and with the fix. Retail
// applies the minimum test to the count of the player it has just dropped; when the clamp
// minimum is greater than the clamp maximum and that count lies between the two, it returns the
// entry now in the dropped player's slot (the candidate that slid in, or the dropped player
// himself when he was the last entry). The fix does not apply the minimum test to a dropped
// player. With the stock constants (minimum and maximum both 2) the two cannot differ.
// Code: src/Common/AI/common_targetmanager.cpp, TargetManager::SelectAttackCandidate.
#ifndef FL_FIX_NPC_ATTACK_CANDIDATE_SKIP
#define FL_FIX_NPC_ATTACK_CANDIDATE_SKIP FL_OPTIONAL_FIXES_DEFAULT
#endif
