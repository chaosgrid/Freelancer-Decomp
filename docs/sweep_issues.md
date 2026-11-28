# Issues found during the sweeps

This is the list of every quirk, bug and deviation that the refactoring sweeps of November 2026 (phases 2 to 10) came across. It exists so that the owner can go through them one by one and decide: keep as retail, or fix. A fix is then recorded in [deviations.md](deviations.md).

State: checked against the source on 2026-11-28 (commit a93eb9d); nothing in the source was changed to produce it. The file paths, line numbers and member names were brought up to date after the later passes (typing and naming of members, new file headers, and the restructuring of files and folders). The naming pass added the entries XS-007 to XS-015: things its reviewers noticed while naming struct members. Those nine were reported by one reviewer each and were not checked a second time.

## How the list was made

The sweeps left about 680 findings in their logs. Five reviewers went through them and, for each one:

- found the code as it is now (the logs predate thousands of renames),
- dropped it if it no longer applies (65 items, listed in the appendix with the reason),
- checked a suspicion against the retail code where the log had not, and
- wrote an entry saying what happens, when it matters, and what a fix would be.

About 410 log items are not in the list because they are not issues: fields and virtual slots that still have no name, near-duplicate functions kept apart because retail has two bodies, wishes for restructuring, notes about the tools, and plain confirmations that a function does what it looks like.

Twelve entries were checked again by hand against the code they cite; all twelve were accurate.

## What to keep in mind

- **Read, not run.** Every entry rests on reading the port and the retail listing. None was reproduced in the running game. The line "Reached by" is a reviewer's judgement from the code, not an observation.
- **The retail checks are mostly from phase 2.** The quirks confirmed against the retail machine code in phase 2 were not checked a second time; the reviewers confirmed that the port still does what phase 2 described. The "Basis" line of each entry says what was read.
- **Line numbers** were correct when the document was written. The function name and the retail anchor are what to search for later.

## How to read an entry

Each entry has an identifier. The letters say who reviewed it: `CA` and `CB` the client, `CO` Common.dll and the physics library, `GA` Content, Server and the network modules, `EN` the render and engine modules, `XS` entries added or merged afterwards.

The kind says what sort of thing it is:

| Kind | Meaning |
|---|---|
| retail-crash | A retail bug the port reproduces that can crash or corrupt memory. |
| retail-leak | A retail bug the port reproduces that loses memory or another resource. |
| retail-logic | Retail computes something wrong or surprising, and the port reproduces it. |
| retail-oddity | Looks wrong, is retail, and has no consequence. |
| port-differs | The port does something retail does not, or lacks something retail does. |
| guard-removed | The port had a safety check that retail lacks, and a sweep removed it. |
| unverified | A suspicion that could not be settled against retail. |
| name-comment | A name or comment is wrong; the code is right. |
| type | A declaration's type does not match how the thing is used. |
| dead-code | Code with no caller. |
| tooling | The build or the repository, not the game. |
| slip-fixed | A port mistake that a sweep corrected to match retail. |

Parts 1 to 5 hold the entries that need a decision each, and every entry there ends with an empty **Decision** line. Parts 6 to 13 are groups that can be decided in one go; any single entry can still be pulled out.

## Where to start

The reviewers named these as the entries a player is most likely to notice:

- CA-026: Nav map group members are all placed at the first member's spot (part 1, freelancer.exe)
- CA-030: Looking up an absent character name never returns (part 1, freelancer.exe)
- CA-031: Server mission objective updates index the waypoint array unchecked (part 1, freelancer.exe)
- CA-010: Thorn compound motion slots index minus one when full or unmatched (part 2, freelancer.exe)
- CA-011: Thorn deformable motion and IK slots index minus one when unmatched (part 2, freelancer.exe)
- CA-015: Capture stack becomes cyclic when a window is pushed twice (part 2, freelancer.exe)
- CA-016: Unregistering the top captured window drops the whole capture stack (part 1, freelancer.exe)
- CB-001: Options page: toggle that just changed marks dirty on the wrong test (part 1, freelancer.exe)
- CB-003: Used-item price rounded three different ways in list, sale and loadout value (part 8, freelancer.exe)
- CB-016: Gate tunnel blue colour offset reads the red curve (part 1, freelancer.exe)
- CB-020: Hot contact flag written by scan index into a contact list that skips entries (part 1, freelancer.exe)
- CB-025: Star ini zone occlusion fade keys write the wrong fields (part 1, freelancer.exe)
- CB-027: Entering an invalid system dereferences a null system (part 1, freelancer.exe)
- CB-028: System switch out message uses a missing gate (part 1, freelancer.exe)
- CO-001: Loot scan stops at the first unwanted or empty loot (part 1, Common.dll)
- CO-020: Gun "joint in motion" test is true when the joints are at rest (part 1, Common.dll)
- CO-022: Costume read from a network buffer can overrun the accessory array (part 3, Common.dll)
- CO-023: Spline length is only the straight line from start to end (part 1, Common.dll)
- CO-039: Single-body friction clamp drops the sign of the impulse (part 1, Common.dll)
- GA-002: Trade guide flee point is relative to the origin, not the ship (part 1, Content.dll)
- GA-011: End of mission unlocks maneuvers only for a player with no ship (part 1, Content.dll)
- GA-016: Loading a mission save gives every ship the first meta guide (part 1, Content.dll)
- GA-030: Joining clients do not receive shield hit points (part 1, Server.dll)
- GA-043: Pop-up dialog packet announces one size and copies another (part 1, RemoteServer.dll)
- EN-003: Material swap on a mesh face group releases twice, adds twice (part 2, RendComp.dll)
- EN-012: Deformable mesh bounding sphere reads normals as vertices (part 1, Deformable2.dll)
- EN-021: Colour ramp blends by the inner time, not the segment (part 1, alchemy.dll)
- EN-049: Unbinding monitor links skips every other link (part 1, Thorn.dll)
- EN-059: Thorn light, subtitle and user-event controls never exist in retail (part 8, Thorn.dll)

## Counts

| Part | Entries |
|---|---|
| 1. Retail bugs the stock game reaches | 47 |
| 2. Retail bugs where it is not known whether the stock game reaches them | 38 |
| 3. Where the port differs from retail and no deviation is recorded | 37 |
| 4. Safety checks the port had and lost | 7 |
| 5. Suspicions that could not be settled | 6 |
| 6. Port differences that are already recorded | 2 |
| 7. Retail bugs out of reach of the stock game | 59 |
| 8. Retail oddities without effect | 27 |
| 9. Wrong or misleading names and comments | 12 |
| 10. Declarations whose type does not match the use | 15 |
| 11. Code without a caller | 7 |
| 12. Build and repository | 2 |
| 13. Port mistakes already corrected to retail | 20 |
| **Total** | **279** |

## 1. Retail bugs the stock game reaches

Bugs of the retail game that the port reproduces and that an unmodified game or a multiplayer peer can trigger. Under the project rule each stays as it is; each is also a candidate for a fix, which would then be recorded as a deviation.

### Part 1: freelancer.exe

#### CA-016: Unregistering the top captured window drops the whole capture stack

*retail-logic; freelancer.exe, Win3D interface (mouse capture)*

When the window being unregistered is the head of the capture stack, the head pointer is set to null instead of to the next entry.

- **Effect:** Any windows that were captured below it silently lose capture, while their `CaptureNext` links stay stale. A later push of one of them takes the "already on the stack" path with a stale link.
- **Reached by:** stock game, rare: a captured window that is deleted while another window is also on the capture stack.
- **A fix would be:** Set the head to the object's `CaptureNext`.
- **Where:** src/freelancer/Client/Interface/win3d.cpp:751-752 `Win3DUnregister`; retail FUN_0059dc00 (0059DC26 `cmp [0067DCE0],edx; jne; mov [0067DCE0],ebx`)
- **Basis:** confidence high: phase 2 retail check; port code line 753. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 03_freelancer (Win3DUnregister).
- **Decision:**

#### CA-022: Server filter "allow new players" can never be switched on

*retail-logic; freelancer.exe, server list filter dialog*

The filter has six conditions (ping, known login, version, allow-new-players, password, LAN) and the match function honours all six, but the dialog's five rows write only bytes +0x04, +0x05, +0x06, +0x08 and +0x09. The byte at +0x07 (`bFilterAllowNewPlayers`) is never set or shown.

- **Effect:** The allow-new-players test in the server list filter is dead: it stays at its default (off) and the player cannot filter servers by it.
- **Reached by:** stock game: the dialog never offers it.
- **A fix would be:** Add a row for it (a new control; retail has none).
- **Where:** src/freelancer/Client/Interface/server_filter_dialog.cpp:181-183 `ServerFilterDialog::ReadControls` / `WriteControls`; src/freelancer/Client/Interface/server_filter.cpp:70 `ServerFilter::Matches`; retail FUN_00562fd0 / FUN_005630f0
- **Basis:** confidence high: phase 2 retail check; grep shows the field is touched only in server_filter.cpp. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 03_freelancer (server_filter_dialog Read/WriteControls).
- **Decision:**

#### CA-023: Page description loader leaves the numeric locale set to "C"

*retail-logic; freelancer.exe, Win3D interface (page description files)*

The loader switches `LC_NUMERIC` to "C" and keeps the return value of `setlocale`, which is the new locale name, not the previous one, then "restores" it at the end.

- **Effect:** After the first page description is loaded, the process stays in the "C" numeric locale for good (decimal point, no thousands grouping), whatever the system locale was.
- **Reached by:** stock game: every page description load.
- **A fix would be:** Save the result of `setlocale(LC_NUMERIC, nullptr)` before the switch.
- **Where:** src/freelancer/Client/Interface/UIPage/ui_page_desc.cpp:184 and :366 `FUiPageDesc::LoadFromFile`; retail FUN_00592230
- **Basis:** confidence high: phase 2 retail check; the port reproduces it by using the same return value. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 03_freelancer (ui_page_desc LoadFromFile).
- **Decision:**

#### CA-026: Nav map group members are all placed at the first member's spot

*retail-logic; freelancer.exe, NeuroNet nav map (group member positions)*

The record pointer is advanced only once, before the loop; the loop tail does not advance it. The count is read, but every iteration uses the first record, so the first member is stored `Count` times.

- **Effect:** On the navigation map every member of the player's group is drawn at the first member's position (or base), so a group of several players shows as one marker.
- **Reached by:** stock game: multiplayer groups of two or more players.
- **A fix would be:** Advance `Record` each iteration.
- **Where:** src/freelancer/Client/NeuroNet/NavMap/nn_navmap_update.cpp:548-570 `NavMapSetGroupPositions`; retail 0048d8a0 (`ADD EBP,4` once at 0048d8dc, loop tail 0048d991 never advances)
- **Basis:** confidence high: phase 2 retail check and the port loop (`Record` is `const` and never advanced). Recorded so far: in a source comment: yes (source comment "Retail bug kept"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 04_freelancer (NavMapSetGroupPositions).
- **Decision:**

#### CA-030: Looking up an absent character name never returns

*retail-logic; freelancer.exe, login manager (character list)*

The search has no end-of-list test: after the tail the traversal restarts at the head. If no character has the name, the loop never ends; with an empty list it dereferences null.

- **Effect:** The client hangs (or crashes) on returning from the game when the saved player name is not in the character list the server returned (intro_focus.cpp:573).
- **Reached by:** stock game, rare: returning to the menu after the character list changed (character deleted or renamed on the server).
- **A fix would be:** Return null after one pass.
- **Where:** src/freelancer/Client/Network/login_mgr.cpp:1270-1277 `CLoginMgr::FindCharacterByName`; retail FUN_005aad30 (`TEST ESI,ESI; JNZ` reloads the head)
- **Basis:** confidence high: read FUN_005aad30 disassembly and the port loop. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 04_freelancer (login_mgr FindCharacterByName).
- **Decision:**

#### CA-031: Server mission objective updates index the waypoint array unchecked

*retail-crash; freelancer.exe, NeuroNet best path (mission objectives from the server)*

The objective index (a byte) from a server message is used to index the mission's waypoint array with no bounds test; the replace path also creates an empty mission entry for an unknown mission id and indexes its empty array.

- **Effect:** A server message with an objective index past the array writes up to 255 * 0x1c bytes past the allocation (heap corruption); for an unknown mission id it writes near address 0.
- **Reached by:** network input: a (modified) server sending a replace-objective or objective-state message with a bad index or mission id.
- **A fix would be:** Check the mission id and the index against the waypoint count.
- **Where:** src/freelancer/Client/NeuroNet/Missions/best_path.cpp:259-260 `BestPathReplaceObjective` and :306 `BestPathSetObjectiveState`; retail FUN_005a5b60 (`MOVZX [ESI+0x20]; IMUL 0x1c`), 005a5e80
- **Basis:** confidence high: phase 2 retail check and the two port functions. Recorded so far: in a source comment: yes (source comments "retail does not bounds-check"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 04_freelancer (best_path ReplaceObjective / SetObjectiveState).
- **Decision:**

#### CA-033: Trade termination assumes the player object is a ship

*retail-crash; freelancer.exe, client network handler (player trade)*

With reason 1 the player's game object is narrowed to a ship by testing its kind; when it is another kind the result is null, and `GetObject()` is called on it. The narrowed equipment object is also used for `sync_cargo` without a test.

- **Effect:** A terminate-trade message arriving while the player's object is not a ship (or has no engine object) crashes the client.
- **Reached by:** network input: the server sends the message; a stock server only does so while the player flies a ship.
- **A fix would be:** Test both narrowed pointers.
- **Where:** src/freelancer/Client/Network/client_iclient.cpp:514-520 `IClientImpl::SendCommonPlayerTradeTerminateTrade`; retail 005a6070 (`SETNE; DEC; AND` narrow, call through vt+0x150)
- **Basis:** confidence high: phase 2 retail check; port code at the lines named. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 04_freelancer (client_iclient SendCommonPlayerTradeTerminateTrade).
- **Decision:**

#### CB-001: Options page: toggle that just changed marks dirty on the wrong test

*retail-logic; freelancer.exe, NeuroNet options (preferences) page*

When a toggle row is the one the player just clicked (its id equals the Id argument), the page is marked dirty if the saved snapshot value EQUALS the new value. Every other toggle row is marked dirty when its state differs from the snapshot. Retail's `FCOMP / TEST AH,0x44 / JP` falls through to the mark only when the two floats are equal.

- **Effect:** After flipping an option away from its saved value the Cancel button stays greyed out (unless some other row differs), and flipping it back to the saved value lights Cancel. The state is corrected the next time UpdateDirty runs with Id -1 (for example after a row refresh).
- **Reached by:** stock game: click any on/off option on the options page.
- **A fix would be:** Test `Snapshot[Index] != Value` for the clicked row; risk: none beyond changing a visible quirk.
- **Where:** src/freelancer/Client/NeuroNet/nn_preferences.cpp:2424 `NnPreferences::UpdateDirty`; retail FUN_004b1f30 0x004b204d
- **Basis:** confidence high: read FUN_004b1f30 listing at 0x004b204d..0x004b205e (JP skips on unequal or unordered, falls to `MOV BL,1` on equal) and the port statement. Recorded so far: in a source comment: yes (source comment "Retail: equal marks it"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 05_freelancer.
- **Decision:**

#### CB-016: Gate tunnel blue colour offset reads the red curve

*retail-logic; freelancer.exe, jump gate tunnel*

The third colour offset of each strip is sampled from `ColorOffsetR` instead of `ColorOffsetB`; the blue curve (built from `min_rgb.z` / `max_rgb.z`) is built and scrolled but never read.

- **Effect:** The blue channel of the tunnel colour variation follows the red channel, and the z components of the tunnel's min and max colour have no effect.
- **Reached by:** stock game: any jump through a gate with a tunnel.
- **A fix would be:** Sample `ColorOffsetB`; risk: changes the look of the stock tunnels.
- **Where:** src/freelancer/Client/Space/Effects/gate_tunnel.cpp:913 and :914 `FGateTunnel::EmitLayer`; retail FUN_004ffe50
- **Basis:** confidence high: read the port lines; phase 2 compared with retail. Recorded so far: in a source comment: yes (header comment "EmitLayer reads R for B"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 06_freelancer.
- **Decision:**

#### CB-020: Hot contact flag written by scan index into a contact list that skips entries

*retail-crash; freelancer.exe, HUD targetable objects*

One contact record is appended per scanned object whose watcher and object are non-null, but the hot index remembered for the cursor is the scan loop counter. After a scan entry with a dead watcher is skipped, the scan index runs ahead of the contact list, and `Contacts[HotIndex].bHot = 1` marks a different contact, or writes past the end of the list when the hot object is the last one.

- **Effect:** The wrong contact is shown as under the cursor (and acted on by the readers that use the scan entry), or a write one or more records past the contact vector's end.
- **Reached by:** stock game, rare: a scanned object disappears from the scanner list between scans while another object is under the cursor.
- **A fix would be:** Keep a separate hot index into the contact list; risk: readers must use the matching index.
- **Where:** src/freelancer/Client/Space/HUD/hud_targetable_objects.cpp:754 `HudTargetableObjects::RebuildContacts` (and readers at :1022, :1525, :1656); retail FUN_004ed180
- **Basis:** confidence medium: read the loop; the retail index behaviour was confirmed in phase 2. Recorded so far: in a source comment: yes (source comment "the scan index doubles as the vector index"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 07_freelancer.
- **Decision:**

#### CB-025: Star ini zone occlusion fade keys write the wrong fields

*retail-logic; freelancer.exe, star sphere (sun) loader*

`zone_occlusion_fade_in` stores its value into the intensity fade-in and then tests and defaults the occlusion fade-in (to 1e-7); `zone_occlusion_fade_out` does the same with the fade-out fields.

- **Effect:** Setting these keys in a star's ini changes the sun intensity fade instead of the zone occlusion fade, and the zone occlusion fade stays at its default.
- **Reached by:** stock game: if stock star ini files use these keys; modded data otherwise.
- **A fix would be:** Store into the occlusion fields; risk: changes the sun fade timing of any file using the keys.
- **Where:** src/freelancer/Client/Space/Environment/star_sphere.cpp:1559 and :1567 `FStarSphere::Load`; retail LAB_00511020 0x00511381..0x00511394, 0x005113b7..0x005113ca
- **Basis:** confidence high: read the port; phase 2 read the dumpbin listing. Recorded so far: in a source comment: yes (source comments "Retail quirk"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 08_freelancer.
- **Decision:**

#### CB-027: Entering an invalid system dereferences a null system

*retail-crash; freelancer.exe, system enter*

After the error "Player trying to ENTER invalid system" the code goes on to call `G_System->GetFile()` on the null system.

- **Effect:** Crash instead of a clean error when the server or save sends an unknown system id.
- **Reached by:** network input: a server telling the client to enter an unknown system; also bad save data.
- **A fix would be:** Return after the error; risk: leaves the client without a system.
- **Where:** src/freelancer/Client/Space/Environment/star_sys.cpp:835 `StarSysEnter`; retail FUN_005545a0 0x005545ef..0x005545f7
- **Basis:** confidence medium: read the port; retail check from phase 2. Recorded so far: in a source comment: yes (source comment "Retail continues without a test"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 08_freelancer.
- **Decision:**

#### CB-028: System switch out message uses a missing gate

*retail-crash; freelancer.exe, client network handler*

When the gate id is not a known solar the handler logs "No facilitator found for SystemSwitchOut" and then reads `Gate->ManagerKind` and later `Gate->get_type`.

- **Effect:** Crash when the server sends a switch-out for a gate the client does not know.
- **Reached by:** network input: a server message naming a gate id that is not registered.
- **A fix would be:** Return after the error; risk: none.
- **Where:** src/freelancer/Client/Space/client_iclient_space.cpp:993 `IClientImpl::SendServerSystemSwitchOut`; retail LAB_0053d500 0x0053d55a
- **Basis:** confidence medium: read the port; retail check from phase 2. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 08_freelancer.
- **Decision:**

#### CB-031: Screen rectangle of a target box uses uninitialised values when projection fails

*retail-logic; freelancer.exe, HUD target brackets*

The two corner points are projected with the camera; when a projection fails the rectangle corner takes raw stack contents left from the earlier call (the shared output slots), not a defined value. The port keeps the same union overlay.

- **Effect:** A target box whose corner cannot be projected is placed at an arbitrary position for that frame.
- **Reached by:** stock game, rare: a corner behind the camera while the box is drawn.
- **A fix would be:** Return a defined rectangle (or skip drawing) on failure; risk: changes how off-screen boxes look.
- **Where:** src/freelancer/Client/Space/HUD/hud_target_base.cpp:510 `HudProjectScreenRect`; retail FUN_004c71b0
- **Basis:** confidence medium: read the port and the FUN_004c71b0 decompilation (outputs shared with the fallback values). Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/LEFT_OPEN 07_freelancer.
- **Decision:**

### Part 1: Common.dll

#### CO-001: Loot scan stops at the first unwanted or empty loot

*retail-logic; Common.dll, AI loot behaviour*

While choosing the nearest loot crate for an AI ship, the scan over the loot in range is meant to skip crates the ship does not want. In retail the three rejection tests (the crate cannot be tractored by the AI, the crate is a commodity or potion kind the personality does not collect, the crate holds zero units) all jump to the code after the loop, so they end the whole scan instead of skipping to the next crate. Only the "already claimed by another ship" test continues the loop.

- **Effect:** An AI ship that wants loot can ignore every crate behind the first unwanted one in its scan list, so it flies past valuable loot that lies after, for example, a non-tractorable or empty crate.
- **Reached by:** stock game: any scan list in which an unwanted crate precedes a wanted one.
- **A fix would be:** Replace the three `break` with `continue`; risk: AI loot collecting becomes more eager than retail.
- **Where:** src/Common/AI/Behaviors/common_lootbehavior.cpp:283 `LootBehavior::AcquireLootTarget`; .cpp:290; .cpp:310; .cpp:314; retail FUN_062ce870
- **Basis:** confidence high: the phase 2 retail check (all three tests jump to 062ceb0f, past the loop) and the port code read in full. Recorded so far: in a source comment: yes (source comment "Retail: each failed test below ends the whole scan"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 09_Common.
- **Decision:**

#### CO-011: Attack candidate that slides into a removed slot is skipped

*retail-logic; Common.dll, AI target manager*

When a player candidate is over the enemy-count clamp and others remain, retail removes it by shifting the following candidates down but steps its loop index forward anyway, so the candidate that moved into the removed slot is never examined for the same clamp test. The port copies this.

- **Effect:** One candidate per removal bypasses the "too many enemies already target this player" check, so one player can be targeted by more AI ships than the clamp intends.
- **Reached by:** stock game, rare: needs two adjacent over-clamp player candidates in one selection.
- **A fix would be:** Do not advance the index after the shift; risk: changes AI target distribution.
- **Where:** src/Common/AI/common_targetmanager.cpp:618 `TargetManager::SelectAttackCandidate`; retail FUN_062ee600
- **Basis:** confidence high: phase 2 retail check (`iVar8 + 1`, `piVar14 + 1`) and port code read. Recorded so far: in a source comment: yes (source comment "Retail: i is not stepped back"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 10_Common.
- **Decision:**

#### CO-015: Unlimited gun joint turns the long way past 180 degrees

*retail-logic; Common.dll, equipment (gun joints)*

The angle error of a gun joint is computed as the absolute difference of the current and desired angle. For a joint without limits, an error above pi is folded to pi minus the error rather than 2 pi minus the error, so the folded value is wrong (it goes negative or falls below the true short-way error).

- **Effect:** Turrets with a full-rotation joint judge "close enough to fire" and "can see target" from a wrong angle error when the target is more than half a turn away, so they may fire or hold fire at the wrong time.
- **Reached by:** stock game, rare: a full-rotation turret with a target behind it.
- **A fix would be:** Use `2*pi - delta`; risk: turret fire timing changes.
- **Where:** src/Common/Equipment/common_cegun.cpp:74 `JointAbsDelta`; retail CanSeeTargetObject 062985ec..06298617 (FSUBR at 06298611)
- **Basis:** confidence high: phase 2 retail check (`FCOM pi; ... FSUBR pi`) and port code read. Recorded so far: in a source comment: yes (source comment "Retail: ... pi - delta"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 10_Common.
- **Decision:**

#### CO-016: Debug print formats into a fixed buffer without a bound

*retail-crash; Common.dll, debug output*

The function formats its message into a 0x100-byte stack buffer with `vsprintf` and then discards it (nothing is printed). A message of 256 characters or more overruns the buffer.

- **Effect:** A long debug message corrupts the stack of the caller and crashes the process.
- **Reached by:** stock game, rare: only callers that pass long text; none found inside Common.
- **A fix would be:** Use `vsnprintf`; risk: none.
- **Where:** src/Common/Core/common_misc.cpp:767 `DebugPrint`; retail 06302dc0
- **Basis:** confidence high: phase 2 retail check (`SUB ESP,0x100` then unbounded `vsprintf`); port code read. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 10_Common.
- **Decision:**

#### CO-019: Reverse equipment traversal needs both equipment lists non-empty

*retail-logic; Common.dll, equipment manager*

Forward traversal returns nothing only when both the external and internal lists are empty. The reverse traversal guard uses "or" instead of "and", so a manager that has only external or only internal equipment never yields anything in reverse.

- **Effect:** The one user (the client's gun effect set-up) sees no equipment for a ship whose guns are all in one list, so effects that depend on the reverse order are not created.
- **Reached by:** stock game: any equipment manager with one empty list.
- **A fix would be:** Use `&&` for the guard; risk: changes client effect set-up.
- **Where:** src/Common/Equipment/common_cequip.cpp:904 `CEquipManager::ReverseTraverse`; retail 0629b540
- **Basis:** confidence high: phase 2 retail guard `ExternalCount == 0 || InternalCount == 0` and port code read; one caller at src/freelancer/Client/Space/Effects/cli_launcher.cpp:1480. Recorded so far: in a source comment: yes (source comment "Retail quirk"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 10_Common.
- **Decision:**

#### CO-020: Gun "joint in motion" test is true when the joints are at rest

*retail-logic; Common.dll, gun equipment; client gun effects*

`IsJointInMotion` returns the logical and of two flags in the yaw and pitch joint records. Retail's joint update sets that flag to 1 when the joint moved less than 1e-4 radians in the tick (bytes at 0629923f: `FLD [esi+14]; FSUB; FABS; FCOMP 1e-4; TEST AH,5; JP` skip, else `MOV AL,1; MOV [ESI+0x18],AL`), so the flag means "settled". The function, which the export names "in motion", therefore returns true at rest.

- **Effect:** The client starts the turret movement sound while the turret is still and stops it while the turret turns, so the sound is probably inverted compared with the intent.
- **Reached by:** stock game: every gun turret with a tracking sound.
- **A fix would be:** Return the negation (and let the client branch accordingly), or rename the export; risk: changes the turret sound behaviour in the client.
- **Where:** src/Common/Equipment/common_cegun.cpp:701 `CEGun::IsJointInMotion`; :210 (`JointChannel::Tick`); user src/freelancer/Client/Space/Effects/cli_launcher.cpp:1897; retail FUN_06297b00, bytes at 0629923f
- **Basis:** confidence medium: both retail instruction sequences read; whether retail's sound really plays at rest was not heard, only inferred from the code. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/RETAIL_QUIRKS 10_Common; phase2/LEFT_OPEN 10_Common.
- **Decision:**

#### CO-023: Spline length is only the straight line from start to end

*retail-logic; Common.dll, spline segments*

The length is summed over `SampleCount` steps whose parameter is computed as an unsigned integer division `i / SampleCount`. That is 0 for every step but the last and 1 for the last, so all steps but one have zero length and the last measures the chord from the first control point to the end.

- **Effect:** A spline move idea gets the chord length instead of the arc length, so a curved path is shorter than it is and the speed profile along it is off.
- **Reached by:** stock game: any spline move with a curved path (for example docking paths).
- **A fix would be:** Compute the parameter as `(float)i / SampleCount`; risk: changes the speed profile of docking and spline flights.
- **Where:** src/Common/Physics/common_crspline.cpp:96 `ICRSplineSegment::get_spline_length`; user src/Common/AI/Ideas/common_splinemoveidea.cpp:138; retail 06332d30
- **Basis:** confidence high: phase 2 retail check (`XOR EDX,EDX; DIV ECX; FILD`) and port code read. Recorded so far: in a source comment: yes (source comment "Retail quirk"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 11_Common.
- **Decision:**

#### CO-026: Tradelane "exit ring" getter returns the last ring passed

*retail-logic; Common.dll, ships and lane action*

The getter returns the ring recorded at offset +0x28 of the lane action (the start of the current leg), where the entrance getter reads +0x20. While the ship is in the lane this field is advanced at every ring hop, so after the first hop it is the last ring passed, not the ring the lane ends at.

- **Effect:** The stop-tradelane notification that the server sends to clients, and the client's own, carry the ring the ship was last at, which is where the ship leaves the lane after a forced exit.
- **Reached by:** stock game: every tradelane exit that goes through stop_tradelane.
- **Where:** src/Common/Objects/common_cship.cpp:866 `CShip::get_tradelane_exit_ring`; users src/Server/Space/server_ship.cpp:897, src/freelancer/Client/Space/client_ship_gameobj.cpp:1611; retail 062b1840, 062c2330
- **Basis:** confidence medium: the phase 2 reading is "last ring passed"; whether that is intended is a judgement; both retail loads read in phase 2. Recorded so far: in a source comment: yes (corrected in phase 2); in deviations.md: no. From: phase2/RETAIL_QUIRKS 11_Common.
- **Decision:**

#### CO-027: Object reputation loader stops reading keys once three are known

*retail-logic; Common.dll, solar reputation objects*

The loop that reads one `[Object]` section ends as soon as `ids_name`, `nickname` and `group` have all been read. Keys that come after that point in the file, such as `ids_info` / `infocard_ids` and `archetype`, are never read, and the key already read in the same iteration is dropped.

- **Effect:** Objects whose file lists the infocard or archetype after `ids_name`, `nickname` and `group` get no infocard or rank in the reputation system.
- **Reached by:** stock game: depends on key order in the data files; not checked.
- **A fix would be:** Test the end condition only at the start of a section; risk: changes which objects get infocards and ranks.
- **Where:** src/Common/Reputation/common_solarreps.cpp:73 `LoadOneObjectSection`; retail 062b8c20 (exit at 062b8d9b)
- **Basis:** confidence medium: phase 2 retail check and port code read; stock key order not inspected. Recorded so far: in a source comment: yes (source comment "Retail quirk kept"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 11_Common.
- **Decision:**

#### CO-028: Direction matrix helper compares a truncated integer with 0.98

*retail-logic; Common.dll, coordinate system helpers*

To pick a reference axis the code takes the dot product of the transform's second column with the direction, truncates it to an integer, takes the integer absolute value, and compares that with 0.98. The author used an integer `abs` on a float, so the value is 0 or 1 and the test is true except for an exact parallel.

- **Effect:** The column-1 branch is taken in nearly all cases, so for nearly parallel inputs the resulting matrix is built from a poor reference axis.
- **Reached by:** stock game: every call; the visible effect is only for nearly parallel directions.
- **Where:** src/Common/Physics/common_csys.cpp:490 `GetDirectionMatrix`; retail 06303c10 (06303cf9..06303d16)
- **Basis:** confidence high: documented with the retail address range and read in the port. Recorded so far: in a source comment: yes; in deviations.md: "`GetDirectionMatrix`: retail compares an integer with 0.98". From: phase2/RETAIL_QUIRKS 11_Common.
- **Decision:**

#### CO-039: Single-body friction clamp drops the sign of the impulse

*retail-logic; Common.dll, IVP friction*

The friction impulse is computed as a signed scalar and then limited to the friction limit. Retail does `FLD ST0; FABS; FCOMP [limit]` and, when the magnitude exceeds the limit, replaces the impulse with +limit, so a negative impulse that is too large becomes a positive one of the limit's size. Equal or unordered magnitudes keep the value.

- **Effect:** A friction impulse that has to be clamped is applied in the opposite direction when its sign was negative, so friction pushes along the wrong way for those contacts.
- **Reached by:** stock game: any single-body contact (a body against fixed geometry) whose needed friction exceeds the friction cone.
- **A fix would be:** Clamp with `copysign(FrictionLimit, Scale)`; risk: changes friction response and all physics replays.
- **Where:** src/IVP/ivp_physics/ivp_contact_point.cpp:543 `IVP_ApplyContactReactionSingle`; retail FUN_063548e0 (06354b4a..06354b59)
- **Basis:** confidence high: retail instructions quoted in phase 2 and the port statement read. Recorded so far: in a source comment: yes (source comment "sign is intentionally dropped"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 18_IVP.
- **Decision:**

#### CO-041: Ball objects in sphere queries are tested in mixed coordinate spaces

*retail-logic; Common.dll, IVP sphere query*

For a ball object, the query centre is transformed into the object's cache-slot space and then compared with the core's world position (`MWorldFCore.vv`). The two are in different spaces, so the sphere-touches-sphere test compares a local point with a world point. Polygon objects use the local point correctly.

- **Effect:** Sphere queries (for example finding what is near a point) can miss ball-shaped objects or report them wrongly, depending on how far the ball is from the world origin.
- **Reached by:** stock game: any sphere query against a ball object (assuming such objects exist in play).
- **A fix would be:** Pass the world centre of the ball with the world query centre; risk: changes query results.
- **Where:** src/IVP/ivp_collision/ivp_sphere_query.cpp:175 `IVP_Sphere_Object_Query::collect_objects_in_node`; retail FUN_063507e0 (063509bb..063509d5)
- **Basis:** confidence medium: phase 2 retail check, port code read; whether stock objects are balls was not checked. Recorded so far: in a source comment: yes (source comment "mixed spaces, exactly as retail passes them"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 18_IVP.
- **Decision:**

#### CO-043: Degenerate edge contact leaves its normal in object space

*retail-logic; Common.dll, IVP mindist minimizer*

When a point projects onto an edge and the cross product of edge and offset is almost zero, the contact normal is a perpendicular of the edge computed in the edge's object space. The normal is not rotated into world space, unlike the regular branch.

- **Effect:** For such near-degenerate edge contacts the collision normal is wrong for any object that is rotated, so the bounce goes in a wrong direction.
- **Reached by:** stock game, rare: a vertex touching exactly along an edge line.
- **A fix would be:** Rotate the normal to world; risk: changes the collision result in the rare case.
- **Where:** src/IVP/ivp_collision/ivp_mindist_minimize.cpp:628 `IVP_Mindist_Minimize_Solver::p_minimize_Leave_PK`; retail FUN_06365280 (0636560c..063656b6)
- **Basis:** confidence medium: phase 2 retail check and port code read. Recorded so far: in a source comment: yes (source comment "LEFT IN K'S OBJECT SPACE, as retail"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 18_IVP.
- **Decision:**

#### CO-050: Sweep estimate for a vertex against an edge counts the second body's omega twice

*retail-logic; Common.dll, IVP ledge sweep solver*

In the third pass the speed bound for body A is its vertex length times its angular speed plus its linear speed. For body B retail multiplies B's cached maximum surface rotation speed by B's angular speed again, so B's term is `MaxSurfaceRotSpeed * AbsOmega + CurrentSpeed` where the symmetric form would use the vertex length.

- **Effect:** The bound for the second body is off, so the first contact between a vertex and an edge may be found slightly early or late; the effect is only on collision timing.
- **Reached by:** stock game: every vertex/edge sweep estimate.
- **A fix would be:** Symmetrise with A's term; risk: changes which contact is found first and thus the whole simulation.
- **Where:** src/IVP/ivp_collision/ivp_ledge_sweep_solver.cpp:1747 `IVP_Sweep_Estimator_Context::EstimateLedgeVertexVsLedgeEdgeContact`; retail FUN_0635f180 (0635f6b4..0635f6e2)
- **Basis:** confidence high: phase 2 retail check with the three instruction addresses and port code read. Recorded so far: in a source comment: yes (source note 4); in deviations.md: no. From: phase2/RETAIL_QUIRKS 18_IVP.
- **Decision:**

#### CO-052: Simple penetration push moves the second object at the first object's position

*retail-logic; Common.dll, IVP anomaly manager*

To separate two overlapping objects the code pushes each along the line between the centres. Retail applies the second object's push at the first core's world position (`ESI = &Core0->vv` pushed before `ESI` is reloaded), and gives both objects a rotation speed of `{delta_time, 0, 0}`.

- **Effect:** The second object receives its separating impulse at the wrong point, which also spins it, and both objects receive the same fixed spin about the x axis.
- **Reached by:** stock game, rare: two overlapping non-fixed physics objects.
- **A fix would be:** Use Core1's position and a zero spin; risk: changes the physics outcome.
- **Where:** src/IVP/ivp_physics/ivp_environment.cpp:670 `IVP_Anomaly_Manager::solve_inter_penetration_simple`; retail FUN_06360fd0 (063610ce..063610d1, 06361090..06361111)
- **Basis:** confidence high: phase 2 retail check and port code read. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 19_IVP.
- **Decision:**

### Part 1: Content.dll

#### GA-001: Goto guide cruise and no-cruise flags are never set

*retail-logic; content.dll, NPC goto and dock guides*

The goto guide description has two flag bytes (force cruise, forbid cruise) that are copied into the guide and handed to SetGuide, but nothing ever writes them except the constructor's zeroing. The description parser (FUN_06f07c30) has no key for them. Retail has the same single writer, so both flags are always 0.

- **Effect:** Scripted goto and dock behaviours can never force or forbid cruise flight; the path code always decides for itself. No visible symptom, the feature simply does not exist.
- **Reached by:** stock game: always, the flags are constant 0.
- **A fix would be:** Add parser keys that write the two bytes if the owner ever wants the feature; no stock data names such keys.
- **Where:** src/Content/Guides/GotoGuides.cpp:727 `FGotoGuide` (the SetGuide calls at 733, 747, 757, 793 pass `bNoCruise` and `bCruise`); src/Content/Guides/Guides.h:226-227 `FMbGotoGuide::bCruise` / `bNoCruise`; retail FUN_06f07b60 (zeroing at 06f07be4 / 06f07bea), guide constructor FUN_06f07ef0 (read at 06f0800b / 06f08017)
- **Basis:** confidence high: whole content.dll.asm has only the ctor zeroing and the guide ctor read (phase 2 listing); port grep shows no writer either. Recorded so far: in a source comment: yes (members carry a "Retail:" note); in deviations.md: no. From: phase2/RETAIL_QUIRKS 13_Content.
- **Decision:**

#### GA-002: Trade guide flee point is relative to the origin, not the ship

*retail-logic; content.dll, trade-route guide*

When a fleeing trade ship is outside the range of the first trade lane ring, the guide answers with a point goto (flee type 3) whose position is the unit direction towards the ring times 10000, without adding the ship's position. FleeBehavior treats a type 3 answer as an absolute point, so the point lies 10000 units from the system origin in the ring's direction instead of 10000 units from the ship. The patrol route's flee path does add the ship position.

- **Effect:** A fleeing trade NPC far from the origin flies towards a point that has little to do with its position (possibly across the system) instead of away towards the lane.
- **Reached by:** stock game, rare: a trade NPC that is attacked while farther than 10000 units from the first ring of its path.
- **A fix would be:** Add the ship position to OutPosition in the type 3 branch; risk is only a changed flight path for fleeing traders.
- **Where:** src/Content/Guides/Guides.cpp:775-779 `FTradeGuide::RequestFleeDestination`; retail FUN_06f07470 (06f075dc-06f0761a)
- **Basis:** confidence high: phase 2 read 06f075dc-06f0761a (FMUL by the 10000 constant, stores to [ECX], [ECX+4], [ECX+8], no add); port code read now. Recorded so far: in a source comment: yes (comment on the function); in deviations.md: no. From: phase2/RETAIL_QUIRKS 13_Content.
- **Decision:**

#### GA-010: Dock permission check seeds reputation with a pointer value

*retail-logic; content.dll, NPC dock queues*

The out-values of GetRep and GetAffiliation are kept in argument slots that are reused. GetRep writes only on success, so when it fails the slot still holds the argument pointer's address, and that address is then read as the reputation id for GetAttitude, GetAffiliation and GetReputation. The port reproduces the 32-bit pointer value with `reinterpret_cast<uintptr_t>`.

- **Effect:** A dock target whose reputation lookup fails produces an attitude looked up for a nonsense id (the pointer value), which then decides whether the ship may dock; the port's seed for Attitude is 1.0 if the lookup also fails.
- **Reached by:** stock game, rare: a dock target object without a reputation group.
- **A fix would be:** Initialise the slots to -1 and refuse when GetRep fails.
- **Where:** src/Content/SpaceSupport/DockQueues.cpp:1535-1551 `CanUseDockTarget`; retail FUN_06f6cb90 (06f6cbd1-06f6cbe8, 06f6cd03-06f6cd36)
- **Basis:** confidence high: phase 2 asm read of the slot reuse; port read now; Win32-only build keeps the address value identical. Recorded so far: in a source comment: yes (comment); in deviations.md: no. From: phase2/RETAIL_QUIRKS 14_Content.
- **Decision:**

#### GA-011: End of mission unlocks maneuvers only for a player with no ship

*retail-logic; content.dll, mission script teardown*

The code calls `lock_maneuvers(shipId, false)` only when the masked ship id is zero (`test eax,3FFFFFFFh / jne` skips the call). That is the inverted test: the call runs only for a player without a ship, with a zero id, and is skipped for a player in space. The player state is not null-tested either.

- **Effect:** A mission that locked the player's maneuvers does not release them when it ends in space; the player stays locked unless something else releases it.
- **Reached by:** stock game, rare: only missions that use Act_LockManeuvers and end while the player is flying.
- **A fix would be:** Call lock_maneuvers when the ship id is non-zero; risk is changed behaviour for lock-maneuver missions.
- **Where:** src/Content/Missions/MissionScript.cpp:833 `FMissionScript::EndMission`; retail LAB_06eb8070 (06eb80e0-06eb80f2)
- **Basis:** confidence high: phase 2 dumpbin of 06eb80e0..f2; port read now. Recorded so far: in a source comment: yes (comment "Retail quirk"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 14_Content.
- **Decision:**

#### GA-015: Finished nag objects are unlinked but never deleted

*retail-leak; content.dll, mission nag messages*

When a nag reports it is done the dispatcher erases it from the map but does not delete the object. The mission's end-of-mission code deletes the nags that are still in the map, so these are never freed.

- **Effect:** Each finished nag leaks its object for the rest of the session; small and bounded by the number of nag actions fired.
- **Reached by:** stock game: every nag that finishes.
- **A fix would be:** delete the nag before erasing it, after checking nothing else owns it.
- **Where:** src/Content/Missions/MissionAct.cpp:1739 `FMissionScript::DispatchNagMessage`; retail FUN_06ecef10 (map erase FUN_06f20e00)
- **Basis:** confidence high: phase 2 read FUN_06ecef10; port read now. Recorded so far: in a source comment: yes (comment "retail does not delete the object"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 14_Content.
- **Decision:**

#### GA-016: Loading a mission save gives every ship the first meta guide

*retail-logic; content.dll, mission save loading*

While reading a save, each `[MetaBehavior]` section appends to a list, and each `[MsnShipSave]` section builds its guide from the first node of that list when the list is non-empty. Nothing empties the list afterwards, so once one ship has had a meta behaviour, every later ship section gets a guide made from that same first node.

- **Effect:** On loading a saved mission, ships without their own meta behaviour that come after a ship with one are given that first ship's guide.
- **Reached by:** stock game, rare: a saved mission with several ships where only some had a meta behaviour.
- **A fix would be:** Clear (or pop) the list after building the guide.
- **Where:** src/Content/Missions/MissionSave.cpp:907-911 `LoadMissionSave`; retail FUN_06f106e0 (guide built by FUN_06f05f00)
- **Basis:** confidence medium: phase 2 read the retail function; port read now; saved-mission shapes in stock data not checked. Recorded so far: in a source comment: yes (comment at the function); in deviations.md: no. From: phase2/RETAIL_QUIRKS 14_Content.
- **Decision:**

### Part 1: Server.dll

#### GA-030: Joining clients do not receive shield hit points

*retail-logic; server.dll, observer and object creation*

When a ship is created for an observer, retail builds a damage list of the shields' hit points and then discards it without storing it, so the creation record's damage list is always empty. Item health comes from the equipment descriptor vector and collision-group health from its own list; shield hit points arrive only with the next damage message for the object. Solars get a full sync when a player enters the system.

- **Effect:** A client that sees a ship for the first time shows its shields at the default (full) value until the first hit.
- **Reached by:** stock game: every time a player sees another player's or NPC's damaged ship for the first time.
- **A fix would be:** Store the built damage list in the create info; wire format already has the field.
- **Where:** src/Server/Space/server_observer.cpp:607-616 (comment at the end of the create-info code); retail FUN_06d07690, callers 06cf588a, 06d0843e, 06d0d256
- **Basis:** confidence high: phase 2 read FUN_06d07690 and the three callers; port comment read now. Recorded so far: in a source comment: yes (comment); in deviations.md: no. From: phase2/RETAIL_QUIRKS 21_Server.
- **Decision:**

#### GA-031: Jettison and mark-object accept destroyed objects

*retail-logic; server.dll, pub::SpaceObj and pub::Player exports*

All other SpaceObj getters use the lookup that also rejects a destroyed object (FUN_06d00670 with is_destroyed). These two use the plain lookup, as retail, so an object that is destroyed but not yet removed is still acted on.

- **Effect:** Jettisoning cargo from, or marking, an object in the short window after its destruction succeeds instead of returning -2.
- **Reached by:** stock game, rare: mission scripts or the player acting on an object in the frame it dies.
- **A fix would be:** Use the live lookup in both.
- **Where:** src/Server/Space/server_pubspace.cpp:632-637 `pub::SpaceObj::JettisonEquipment` (`Server_LookupGameObject`); src/Server/server_pubplayer.cpp:65-69 `pub::Player::MarkObj`; retail 06cf9390 and 06d54970 (call FUN_06d006c0 directly)
- **Basis:** confidence high: phase 2 read both call sites; port read now. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/RETAIL_QUIRKS 21_Server.
- **Decision:**

### Part 1: RemoteServer.dll

#### GA-039: Remote server loop leaks packets and skips only the id

*retail-leak; remoteserver.dll, packet dispatch on the client side*

For every packet in a received message the loop reads the two-byte id, then allocates and decodes. When allocate or decode fails it skips only the two id bytes and carries on parsing the rest of the data as if it were ids. A failed decode also leaves the allocated packet unreleased.

- **Effect:** One packet that fails to decode leaks its memory and the rest of the message is read as garbage ids (mostly further failures). The earlier "spins forever" claim in the log was wrong.
- **Reached by:** network input: a corrupt or truncated packet from the server.
- **A fix would be:** Release the packet on failure and drop the rest of the message.
- **Where:** src/RemoteServer/IServerImpl.cpp:70-92 `RpcDispatchMsgs`; retail 06bd9cd0 (06bd9cfa, 06bd9d47)
- **Basis:** confidence high: phase 2 read 06bd9cd0 by dumpbin; port read now. Recorded so far: in a source comment: yes (comment "a failed Decode leaks the packet"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 22_net.
- **Decision:**

#### GA-041: Chat message packet from the client never carries the sender

*retail-logic; remoteserver.dll, chat submit*

SubmitChat stores the message size, the data and the target id, and never stores the sender id parameter.

- **Effect:** The sender field of the outgoing packet stays at its constructor value; whether the receiver relies on it was not traced.
- **Reached by:** stock game: every chat message.
- **Where:** src/RemoteServer/IServerImpl.cpp:1097-1112 `IServerImpl::SubmitChat`; retail 06bd9040
- **Basis:** confidence high: phase 2 read 06bd9040; port read now. Recorded so far: in a source comment: yes (comment); in deviations.md: no. From: phase2/RETAIL_QUIRKS 22_net.
- **Decision:**

#### GA-043: Pop-up dialog packet announces one size and copies another

*retail-logic; remoteserver.dll, remoteclient.dll, rpclocal.dll, pop-up dialog packet*

The encoder writes the second block's length SizeB but reserves and copies SizeA bytes from the second block's buffer. When the two blocks have different lengths the stream is desynchronised, and when SizeA is larger than SizeB the copy reads past the second buffer.

- **Effect:** In multiplayer a pop-up whose title and text differ in size produces a stream the receiver parses wrongly (wrong text, or a rejected packet), and may leak heap bytes.
- **Reached by:** stock game, rare: multiplayer only (single player never serialises); every ActPopUpDialog / pub::Player::PopUpDialog whose two blocks differ in size.
- **A fix would be:** Copy SizeB bytes in the encoder.
- **Where:** src/RemoteCommon/remote_packet_codecs.cpp:1182-1194 `FRpcPopUpDialogPacket::Encode` (`PutBlock(DataB, SizeA)`); src/rpclocal/rpc_wire_ch1.cpp:275-124 `FPacket_FLPACKET_COMMON_POP_UP_DIALOG::Encode`; retail RS 06bfdde0 (06bfdede, 06bfdf14), rpclocal LAB_06da5de0 (06da5ede, 06da5ee8)
- **Basis:** confidence medium: phase 2 listing and port code read now; whether the two stock FmtStr blocks have equal sizes was not checked. Recorded so far: in a source comment: yes; in deviations.md: "rpclocal.dll -- the last 22 wire codecs and the per-type packet dump". From: phase2/RETAIL_QUIRKS 22_net, 23_net.
- **Decision:**

#### GA-044: Accepting a trade does not read the target player

*retail-logic; remoteserver.dll, remoteclient.dll, player trade packet*

For the accept-trade action the decoder writes the packet's `TargetPlayer` into the input stream instead of reading it. The packet's target stays at its constructor value (0) and four bytes of the received buffer are overwritten.

- **Effect:** The server (or client) sees target player 0 on an accept message.
- **Reached by:** stock game: every accept-trade message in multiplayer; the effect depends on whether the receiver uses the field (not checked).
- **A fix would be:** Read the dword with `GetUncounted`.
- **Where:** src/RemoteCommon/remote_packet_codecs.cpp:1116-1120 `FRpcPlayerTradePacket::Decode` (`PutUncounted(&TargetPlayer, 4u)`); retail RS 06c004ab, RC 06b691bb
- **Basis:** confidence medium: phase 2 asm and port code read now; consumers of TargetPlayer for accept not traced. Recorded so far: in a source comment: yes (comment "Native decoder bug kept"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 22_net.
- **Decision:**

### Part 1: alchemy.dll

#### EN-021: Colour ramp blends by the inner time, not the segment

*retail-logic; alchemy, colour ramps*

When the packed colour of the outer ramp is evaluated between two keys, the blend weight is the inner time times 255, not the position of the outer time inside the key segment; the blend runs from the next key towards the floor key. With one key the floor key is returned.

- **Effect:** Colour changes along the outer ramp are blended by an unrelated weight, so intermediate colours do not follow the outer time.
- **Reached by:** stock game: any packed colour ramp with two or more outer keys.
- **A fix would be:** use the segment weight; changes particle colours.
- **Where:** src/alchemy/alchemy_ramp.cpp:141 `FRampColorRamp::EvalPacked`; retail 06241320
- **Basis:** confidence medium: retail bytes decoded in phase 2 (no Ghidra function); port matches. Recorded so far: in a source comment: yes (comment); in deviations.md: no. From: phase2/RETAIL_QUIRKS 26_render (EvalPacked).
- **Decision:**

#### EN-022: Animated transform checks only the first key of each channel

*retail-logic; alchemy, animated transform*

The loop meant to test every key of a channel against the default always asks for key 0 (the index register is zeroed once and never advanced).

- **Effect:** A channel is flagged as default when its first key is, regardless of later keys, so the transform may be treated as unanimated.
- **Reached by:** stock game, rare: channels with several keys where the first is the default.
- **A fix would be:** pass the loop index.
- **Where:** src/alchemy/alchemy_ramp.cpp:2065 `FFxAnimatedTransform::UpdateChannelFlags`; retail FUN_06243850
- **Basis:** confidence high: phase 2 compared the retail loop. Recorded so far: in a source comment: yes (comment at 2049); in deviations.md: no. From: phase2/RETAIL_QUIRKS 26_render (UpdateChannelFlags).
- **Decision:**

#### EN-023: Oriented appearance descriptor leaks one transform

*retail-leak; alchemy, oriented appearance descriptor*

A new animated transform is created, stored through a helper that adds a reference, and the creator's reference is never released, so the count stays at 2 for one holder.

- **Effect:** One transform object is leaked per oriented appearance descriptor.
- **Reached by:** stock game: every oriented appearance descriptor.
- **A fix would be:** Release after the store as the beam variant does.
- **Where:** src/alchemy/alchemy_appearances.cpp:1416 `BuildOrientedDescriptorRamps`; retail FUN_0622b3e0
- **Basis:** confidence high: phase 2 compared FUN_0622b3e0 with the beam builder. Recorded so far: in a source comment: yes (comment at 1410); in deviations.md: no. From: phase2/RETAIL_QUIRKS 26_render (BuildOrientedDescriptorRamps).
- **Decision:**

### Part 1: Deformable2.dll

#### EN-009: Skeleton loader moves the parent file system up instead of the child

*retail-logic; Deformable2, skeleton loading*

After reading a bone's "Bone to root", the loader opens the node ".." to leave the "DFMSkeleton" node it entered on the child file system, but it issues the call on the parent file system argument, not on the child.

- **Effect:** The parent file system's current node is moved up once per bone that has a DFMSkeleton node, while the child is simply released; for a parent at its root the call fails harmlessly. Further lookups through the parent file system may then resolve against the wrong directory.
- **Reached by:** stock game, rare: every loaded deformable skeleton with DFMSkeleton nodes takes this path; the visible effect depends on how the parent node is used afterwards, which was not traced.
- **A fix would be:** call OpenNode("..") on Child; risks nothing if the parent is not relied on.
- **Where:** src/Deformable2/Deformable.cpp:137 `FSkeleton::Load`; retail FUN_065f1100 (065F12BB, argument at `[esp+214h]`)
- **Basis:** confidence medium: retail operand confirmed in phase 2; consequence for the parent not traced. Recorded so far: in a source comment: yes (comment at 136); in deviations.md: no. From: phase2/RETAIL_QUIRKS 24_render (LoadSkeleton).
- **Decision:**

#### EN-012: Deformable mesh bounding sphere reads normals as vertices

*retail-logic; Deformable2, part archetype bounds*

The vertex array of a deformable mesh is built as interleaved 0x18-byte records (position then normal), but the bounding-sphere code walks it as an array of plain 12-byte positions. Retail does the same (its loop advances by 0xC bytes). For N vertices it therefore reads the first N/2 positions interleaved with their normals, and the last half of the loop's range runs over data past the first half of the records.

- **Effect:** The sphere centre and radius of every deformable archetype are computed from a mix of vertex positions and normals; the radius is likely too small or too large depending on the mesh, which can affect culling and LOD of deformable models (characters and similar).
- **Reached by:** stock game: every deformable mesh whose bounding sphere is requested.
- **A fix would be:** step by 0x18 bytes; changes the bounds the game ships with and could alter culling.
- **Where:** src/Deformable2/DeformablePartArchetype.cpp:775 `FMeshArchetype::GetBoundSphere`; retail LAB_065f8d00 (bytes 065f8d73 `mov edx,0Ch`, 065f8e30 `add edx,0Ch; add edi,0Ch`)
- **Basis:** confidence medium: read the retail bytes for the loop stride and the port's record layout (`FillStreamDesc` stride 0x18); did not decompile the whole function. Recorded so far: in a source comment: no; in deviations.md: no. From: phase5/locals-engine-a Suspected issues (GetBoundSphere).
- **Decision:**

### Part 1: Thorn.dll

#### EN-049: Unbinding monitor links skips every other link

*retail-crash; Thorn, entity monitors*

After removing the reciprocal link and erasing a node, the loop continues at the saved next node's next pointer, skipping one link, and with a self-link leaves the node dangling.

- **Effect:** With two or more monitor links the second one is left in place, so another entity keeps a pointer to the destroyed entity.
- **Reached by:** stock game: an entity with two or more monitor links being destroyed or rebound.
- **A fix would be:** continue at the saved next node.
- **Where:** src/Thorn/ThornSceneHelpers.cpp:795 `UnbindMonitorChildren`; retail FUN_06f416b0
- **Basis:** confidence medium: phase 2 read the retail loop; consequence derived from the code. Recorded so far: in a source comment: yes (comment at 2711); in deviations.md: no. From: phase2/RETAIL_QUIRKS 28_engine (UnbindMonitorChildren).
- **Decision:**

## 2. Retail bugs where it is not known whether the stock game reaches them

The bug is established; what was not traced is whether the game's own data and scripts ever get there. Each entry says what would settle it.

### Part 2: freelancer.exe

#### CA-003: Leaving a system can destroy a light twice and relink it

*retail-crash; freelancer.exe, game lights (star system leave)*

For every light the function takes a reference, detaches its animation (which may release one reference and destroy the light), then disables it again, releases one more reference and destroys it. Only a count of exactly zero skips the relink into the local list; a light that was already destroyed by the detach, or whose count went negative, is still disabled, released again and relinked.

- **Effect:** A light whose count was 0 or less when the system is left is destroyed twice and then enabled through a freed object, which corrupts the heap or crashes the client during the system change.
- **Reached by:** unknown: a normal light has count 1 (the list's reference) and takes the safe path; a light would need to sit in the list with a count of zero, which no code seen so far produces. Only an over-released light (an extra Release by an effect) would trigger it.
- **A fix would be:** Return the light to the next iteration right after a destroy (do not disable, release or relink a destroyed light).
- **Where:** src/freelancer/Client/Common/Graphics/engine_light.cpp:1587-1603 `GameLightLeaveSystem`; retail FUN_005383c0 (`jg` after the detach, `cmp edi,ebx; je 00538498`)
- **Basis:** confidence medium: read the port function against the phase 2 check of FUN_005383c0; I did not find a path that leaves a light with count 0 in the list. Recorded so far: in a source comment: yes ("Retail quirk"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 01_freelancer (GameLightLeaveSystem).
- **Decision:**

#### CA-005: Copying a LOD list loses the copy and leaks it

*retail-leak; freelancer.exe, client archetype companions (LOD ranges)*

The function frees the destination's LOD chain, then copies the source nodes one by one, but it uses the destination slot itself as the walking cursor and ends each pass by overwriting it with the new node's `Next`. On return the destination slot therefore holds the last copy's `Next`, which is null, and the copied nodes are unreachable.

- **Effect:** After a redefine or inherit the recipient has an empty LOD list (its LOD pick is -1) and one allocation of 0x34 bytes per source node is leaked.
- **Reached by:** unknown: `Root::redefine` (Common.dll, Archetypes/common_archetype.cpp:532) forwards to the companion's `Redefine` whenever an archetype is redefined from a donor; whether any stock data does that was not traced. The base `Inherit` is only used with `inherit =` in `[Light]`, whose companion has its own Inherit.
- **A fix would be:** Keep a separate cursor and store the first copy into the slot.
- **Where:** src/freelancer/Client/Common/client_cliobj.cpp:853-872 `CopyLodChain` (callers :1425 `FCliObj::Redefine`, :1488 `FCliObj::Inherit`, :2867 `FCliMunition::Redefine`); retail FUN_00402500
- **Basis:** confidence high: phase 2 retail check plus the port function; the effect on LOD pick follows from `LodHead == nullptr` handling in `FCliObj::RecomputeLodPick`. Recorded so far: in a source comment: yes (the aliasing part only: deviations.md "FUN_00402500 aliasing: base Inherit of ICliObj"); in deviations.md: the leak itself is described in the source comment. From: phase2/RETAIL_QUIRKS 01_freelancer (CopyLodChain).
- **Decision:**

#### CA-010: Thorn compound motion slots index minus one when full or unmatched

*retail-crash; freelancer.exe, game flow Thorn scripting (compound objects)*

Both functions search a 16-slot table of running motions and leave the slot index at -1 when nothing is found (no free slot when starting; no running motion with the event id when stopping), then index the arrays with -1 anyway. With the retail layout `EventId[-1]` is `Playback[15]`, `bPlaying[-1]` is the top byte of `EventId[15]` and `Playback[-1]` is the last float of the local orientation matrix; the port has the same layout (static_asserts at the top of the file).

- **Effect:** A stop for a motion that is not running is not harmless: the free slots hold -1, so `bPlaying[-1]` reads 0xff, the code then stops and destroys the "playback" whose id is the bit pattern of the orientation matrix element, and writes -1 into that matrix element (a NaN) and zero into the top byte of the last event id. A 17th simultaneous motion writes its event id and playback id over the previous array and the matrix.
- **Reached by:** unknown: needs a Thorn script that issues STOP_MOTION for an event id that is not running (or more than 16 overlapping motions) on a compound. Not traced through the stock scripts.
- **A fix would be:** Return when no slot was found.
- **Where:** src/freelancer/Client/GameFlow/Thorn/gf_thorn_compound.cpp:174-176 `FThornCompound::StartMotion` and :208-215 `FThornCompound::StopMotion`; retail FUN_004513b0 / FUN_00451450
- **Basis:** confidence medium: read both port functions and the constructor (free slots hold -1 / 0), and the phase 2 retail check of the `-1` indexing; the consequences of `StopPlayback` / `DestroyScript` with a float bit pattern were not followed into DALib. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 02_freelancer (gf_thorn_compound StartMotion / StopMotion).
- **Decision:**

#### CA-011: Thorn deformable motion and IK slots index minus one when unmatched

*retail-crash; freelancer.exe, game flow Thorn scripting (characters)*

The motion table (32 slots of 0x10 bytes at +0x78) and aim table (slots of 0x3c bytes at +0x278) are searched the same way as the compound's; when nothing matches the index stays -1, and the code works on the slot in front of the table. For motions that is the object's own header (`this + 0x68`: the reference byte, the character pointer, the actor name, and the low byte of the floor height); for aims it is `this + 0x23c`, inside the last motion slots. Retail only guards `StartIk`.

- **Effect:** A stop for a motion that is not running calls `RemoveMotionHandle` with the reference byte as handle and, if the low byte of the floor height is non-zero, destroys a "handle", releases a script id taken from the character pointer, and writes null over the character pointer and -1 over the actor name. The next call through `Character` then crashes. A stop or update of an IK that is not running flips bytes inside the last motion slots.
- **Reached by:** unknown: needs a Thorn script that stops a motion or IK that was never started (or more than 32 motions). Not traced through the stock scripts.
- **A fix would be:** Return when no slot is found.
- **Where:** src/freelancer/Client/GameFlow/Thorn/gf_thorn_deformable.cpp:111 `FThornDeformable::StartMotion`; :160 `StopMotion`; :386 `StopIk`; :414 `UpdateIk`; retail LAB_00452240, LAB_004523a0, FUN_00452a30, LAB_00452680
- **Basis:** confidence medium: read the four port functions with the static_asserts on the strides and offsets (lines 22-28) and the phase 2 retail check; effects follow from the layout. Recorded so far: in a source comment: yes (source comments describe the members that are hit); in deviations.md: no. From: phase2/RETAIL_QUIRKS 02_freelancer (gf_thorn_deformable StartMotion / StopMotion / StopIk / UpdateIk).
- **Decision:**

#### CA-015: Capture stack becomes cyclic when a window is pushed twice

*retail-logic; freelancer.exe, Win3D interface (mouse capture)*

The capture stack is a linked list through each window's `CaptureNext`. A window whose next pointer is null is pushed without searching for it. If it is already the tail (or the only entry), it is pushed again, which makes its next pointer point to itself or builds a cycle.

- **Effect:** Every later walk of the capture stack (`Win3DRemoveCapture`, hit testing under capture) loops forever, so the interface hangs, or the capture can never be released.
- **Reached by:** unknown: a control that calls the push twice while it is the only captured window (for example a press and a double click both pushing). The callers are listed in Interface (scroll_control, ui_table, nn_button_control...); whether stock input reaches it was not traced.
- **A fix would be:** Push only when the window is not already on the stack (always search).
- **Where:** src/freelancer/Client/Interface/win3d.cpp:592-594 `Win3DPushCapture`; retail FUN_0059d8d0 (0059D8D6 `mov edi,[ecx+38h]; test edi,edi; je 0059D946`)
- **Basis:** confidence medium: phase 2 retail check; the port code and the removal walk at win3d.cpp:626-646 show the cycle; no run-time reproduction. Recorded so far: in a source comment: yes ("Retail:"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 03_freelancer (Win3DPushCapture).
- **Decision:**

#### CA-020: Text message button reads the payload after skipping it

*retail-crash; freelancer.exe, Win3D interface (UiTextMsgButton)*

The creation data block is used only if non-null, but the style name is read from it unconditionally afterwards.

- **Effect:** Creating the button with no data block crashes the client.
- **Reached by:** unknown: every creator seen passes a block; a page description with a text message button and no payload would trigger it.
- **A fix would be:** Read the style name only when the payload is non-null.
- **Where:** src/freelancer/Client/Interface/UIPage/ui_text_msg_button.cpp:153 `UiTextMsgButton::Create`; retail FUN_00599f60 (00599fa6 `jz 0059a08f` skips the block, 0059a098 `mov eax,[edi+14h]`)
- **Basis:** confidence high: phase 2 retail check and the port code. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 03_freelancer (UiTextMsgButton::Create).
- **Decision:**

#### CA-029: Dealer functions use the market and the partner window untested

*retail-crash; freelancer.exe, NeuroNet dealer (buy ship, can-buy, max count)*

The current base's market is taken from the location data and used without a null test in `BuyShip` and `GetMaxBuyCount` (only `CanBuyGood` tests it). All three read the partner inventory window (`Inventory`) without a test, although `RestorePlayerShipView` in the same file does test it.

- **Effect:** If the player is not docked at a base with a market or the dealer is open without a partner window, the dealer crashes the client with a null read.
- **Reached by:** unknown: the dealer window is only built at a base with a market and with its partner; a modded base or a window created out of order would trigger it.
- **A fix would be:** Return early when the market or partner is null.
- **Where:** src/freelancer/Client/NeuroNet/Economy/nn_dealer.cpp:1311 `NnDealer::BuyShip` (market and `Inventory->SavedLoadout`); :1717 and :1792 `GetMaxBuyCount` (market, `Inventory->Mode`); :1489 `CanBuyGood` (`Inventory->Mode`); retail 00483ae0 / 004837a0 (004837eb) / 00482e00 (00482ea1)
- **Basis:** confidence medium: phase 2 retail check of the three functions; read the port code. Recorded so far: in a source comment: yes (source comments "not null-tested"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 04_freelancer (nn_dealer BuyShip, CanBuyGood, GetMaxBuyCount).
- **Decision:**

#### CB-005: Trade "?" button uses the item list without a null test

*retail-crash; freelancer.exe, NeuroNet trade screen*

On the "?" path the code uses the list pointer (`List->SelectedItem`, `ShowInfoCard(List, 1)`, `List->Refresh`) although the earlier branch of the same function tests it; the jump at 0x004c3519 goes straight to the use.

- **Effect:** If the button is not one of a list's rows (list pointer null) the client crashes when "?" is pressed.
- **Reached by:** unknown: the list is found from the pressed button; whether a "?" button can exist without a list needs the creation code of the trade page (not traced).
- **A fix would be:** Return when `List` is null; risk: none.
- **Where:** src/freelancer/Client/NeuroNet/Economy/nn_trade.cpp:1509 `NnTrade::SetProperty` (case 0x26); retail FUN_004c2d50 0x004c3519
- **Basis:** confidence low: read the port code and the retail address cited by phase 2; did not trace whether List can be null. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 05_freelancer.
- **Decision:**

#### CB-014: Effect freeze and kill call themselves forever when no owner is watched

*retail-crash; freelancer.exe, space effects*

When the effect has an engine instance (`EngineIndex != -1`) but its owner watcher is empty, both functions link the effect into its type list and then call themselves with nothing changed. The recursion has no exit.

- **Effect:** Stack overflow crash of the client.
- **Reached by:** unknown: needs an effect with an engine instance and no watched owner at the time of Kill or FreezeToWorld; stock game has not been seen to do this, and which of the callers (beam_effect.cpp, client_equip_fx.cpp:2457, cli_launcher.cpp:248/1715/1761) could reach it was not traced.
- **A fix would be:** Return after the link instead of recursing (or bake the instance); risk: changes which effects keep an engine instance.
- **Where:** src/freelancer/Client/Space/Effects/effect_base.cpp:243 `FEffectBase::FreezeToWorld` and :262 `FEffectBase::Kill`; retail FUN_004f7db0 (call at 0x004f7e17), FUN_004f7bd0 (call at 0x004f7c37)
- **Basis:** confidence medium: retail check was done in phase 2; port code read. Recorded so far: in a source comment: yes (source comments "Retail quirk kept"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 06_freelancer; phase7/client-space Suspected issues.
- **Decision:**

#### CB-015: Detaching a part reads address 0x40 for a light-only effect node

*retail-crash; freelancer.exe, gameobject effect list*

For an effect list node that has only a light (no particle, no sound) the code reads the instance index from the absolute address 0x40 (retail `MOV EAX,[0x00000040]`).

- **Effect:** Access violation when a ship part with such a node is detached.
- **Reached by:** unknown: needs a list node holding only a light; which stock equipment creates such nodes was not traced.
- **A fix would be:** Skip nodes without particle or sound; risk: none.
- **Where:** src/freelancer/Client/Space/Effects/cli_launcher.cpp:413 `CliEffectListDetachPart`; retail FUN_004fd230 0x004fd27f
- **Basis:** confidence medium: read port code and the anchor from phase 2. Recorded so far: in a source comment: yes (source comment "retail faults there"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 06_freelancer.
- **Decision:**

#### CB-019: HUD tractor, group invite and target sync use a possibly null ship

*retail-crash; freelancer.exe, HUD target panel*

The object watched by the target panel is narrowed to a ship (`HudShipOfObjRw`, retail FUN_00543320, which returns null for a missing watched object or a non-ship) and the result is used at once (`get_target`, `VerifyTarget`), with no test. The three retail sites do the same.

- **Effect:** Pressing the tractor or group-invite key, or the panel's per-frame sync, crashes when the watched object is null or not a ship.
- **Reached by:** unknown: the panel watches the player's own object; a null or non-ship watched object while the keys are live (death, loading) was not traced.
- **A fix would be:** Return early on a null ship; risk: none.
- **Where:** src/freelancer/Client/Space/HUD/hud_target.cpp:1573 (USER_TRACTOR_BEAM), :1650 (USER_GROUP_INVITE), :1979 `HudTarget::SyncPlayerTarget`; retail 0x004e2aa5, 0x004e2c6d, FUN_004e3bd0
- **Basis:** confidence medium: read FUN_00543320 (returns 0 unless class bits 0x503 are set) and the port sites. Recorded so far: in a source comment: yes (source comments "Retail: no null test of the ship"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 07_freelancer.
- **Decision:**

#### CB-024: Weapon list click checks the row but indexes by scrolled position

*retail-crash; freelancer.exe, HUD status weapon list*

The click handler tests the clicked row (0..9) against the number of weapons and then indexes `Weapons[WeaponTopRow + Row]`. The scroll position is clamped only when the list is next refreshed.

- **Effect:** Clicking a row right after a scroll that moved the top row beyond `size - 10` reads past the end of the weapon vector.
- **Reached by:** unknown: depends on whether the scroll bar can deliver a top row beyond the clamp (range is 0..Count-1 at hud_status.cpp:1390).
- **A fix would be:** Test `WeaponTopRow + Row` against the size; risk: none.
- **Where:** src/freelancer/Client/Space/HUD/hud_status.cpp:869 `HUD_Status::SetProperty` (click); retail FUN_004db1c0
- **Basis:** confidence low: read the click code and the scroll range; did not run it. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/RETAIL_QUIRKS 07_freelancer.
- **Decision:**

### Part 2: Common.dll

#### CO-002: AI code calls ship methods on a null ship pointer

*retail-crash; Common.dll, AI behaviours and target manager*

Each site converts the owner's object to a `CShip*` only when its class bits say "ship", leaving the pointer null otherwise, and then calls `get_formation_followers` or `request_exit_tradelane` on it without a null test. Retail does the same, and the port reproduces it, so a non-ship owner (or an owner with no game object) calls a member function with `this == nullptr`. `get_formation_followers` then walks the follower vector at a small offset from null and `request_exit_tradelane` searches the action list at a small offset from null.

- **Effect:** The process crashes (access violation) when one of these behaviours runs for an owner that is not a ship.
- **Reached by:** unknown: AI behaviour managers are only created for ships in stock data; a script or mod that gives a non-ship object a behaviour manager would reach it.
- **A fix would be:** Test the `CShip*` for null before each call; risk: none, retail never survives that path.
- **Where:** src/Common/AI/Behaviors/common_gotobehavior.cpp:358 `FFormationLeaderState::ComputeFormationFollowerEnvelope`; src/Common/AI/common_targetmanager.cpp:1140 `TargetManager::UpdateAttackTargetOverride`; src/Common/AI/Behaviors/common_itlbehavior.cpp:89 `InstantTradeLaneBehavior::RequestExitTradeLane`; src/Common/AI/Behaviors/common_basefollowerbehavior.cpp:586 `BaseFollowerBehavior::OnEvent`; src/Common/AI/Behaviors/common_dockbehavior.cpp:465 `DockBehavior::Disengage`; retail FUN_062b4ac0 (get_formation_followers), FUN_062b1870 (request_exit_tradelane)
- **Basis:** confidence medium: phase 2 recorded each site as read in retail (null this passed through); the port code was read, retail not re-read for every site. Recorded so far: in a source comment: yes (source comments "as retail" at each site); in deviations.md: no. From: phase2/RETAIL_QUIRKS 09_Common ("Already marked as retail").
- **Decision:**

#### CO-007: Move idea throttle scale passes a float's bits as the thrust type

*retail-logic; Common.dll, AI move idea*

The move idea picks the thrust equipment type from its mode (engine, tradelane or cruise). For any other mode the default arm of the retail switch reuses its input, so the float scale value's raw bit pattern is passed to the throttle helper as the thrust type. The port reproduces this with a `memcpy` of the float into an int.

- **Effect:** For a mode outside 0..2 the throttle is computed for a nonsense thrust type, so the ship's throttle is wrong (or the helper reads a table entry out of range).
- **Reached by:** unknown: the launch behaviour passes `SetMode` a variable; whether it can ever be outside 0..2 was not traced.
- **A fix would be:** Make the default arm use the engine type; risk: none if the mode is always valid.
- **Where:** src/Common/AI/Ideas/common_moveidea.cpp:548 `MoveIdea::SetThrottleScale`; retail FUN_062d5a20
- **Basis:** confidence medium: port code and comment read; the retail switch not re-read. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 09_Common ("Already marked as retail", MoveIdea::SetThrottleScale default arm).
- **Decision:**

#### CO-036: Docking sphere keyword "pad" gives the ring type

*retail-logic; Common.dll, ship and solar archetype loader*

The table that maps the `docking_sphere` keyword to a docking type lists `pad` with value 6, the value of `ring`, because the archetype table has no pad type; value 2 (`TERM_PAD`) exists only for the launch keyword in the object lists. The retail table at 063eca00 reads: berth 1, moor_small 3, moor_medium 4, moor_large 5, ring 6, pad 6, jump 7, airlock 8.

- **Effect:** A docking sphere declared `pad` is handled as a ring: the game reports it as terminal type 6.
- **Reached by:** unknown: depends on whether any stock solar uses `docking_sphere = pad`.
- **Where:** src/Common/Archetypes/common_archetype_ships.cpp:49 `DockTypeTable`; retail table PTR_s_berth_063eca00
- **Basis:** confidence high: the table was read with peread (pad entry value 6). Recorded so far: in a source comment: yes (enum comment in common_iface.h:151); in deviations.md: no. From: phase6/common-rest Suspected issues.
- **Decision:**

#### CO-040: Phantom exit radius is read from a null phantom

*retail-crash; Common.dll, IVP mindist manager*

The function takes the phantom controller of the first object and, when that is null, takes the second object's without testing it, then reads its exit radius and client data. A mindist between two objects that both have no phantom controller dereferences null.

- **Effect:** The process crashes inside the physics step.
- **Reached by:** unknown: callers pass mindists that are in or near a phantom (the gate zones), so both objects having no phantom is probably impossible; not traced.
- **A fix would be:** Return when both phantoms are null; risk: none.
- **Where:** src/IVP/ivp_collision/ivp_mindist_manager.cpp:331 `IVP_Mindist_Manager::recalc_exact_mindist`; retail FUN_06350460 (063504d1..063504e1)
- **Basis:** confidence medium: phase 2 retail check and port code read; reachability not traced. Recorded so far: in a source comment: yes (source comment ":063504de"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 18_IVP.
- **Decision:**

#### CO-042: Ray check handles a null object by reading it anyway

*retail-crash; Common.dll, IVP ray solver*

A null object skips the flag filters (jump at 0634a7d7) and the function then reads the object type from it. The caller passes the physics body pointer of a game object, which is null when the object has no body.

- **Effect:** The ray cast crashes the process when it reaches an object without a physics body.
- **Reached by:** unknown: depends on whether objects without a body can be in the list the ray scans.
- **A fix would be:** Return for a null object; risk: none.
- **Where:** src/IVP/ivp_collision/ivp_ray_solver.cpp:284 `IVP_Ray_Solver::check_ray_against_object`; caller src/Common/Physics/common_physys_query.cpp:569; retail FUN_0634a7d0 (0634a7d7..0634a7fe)
- **Basis:** confidence medium: phase 2 retail check and port code read; list contents not traced. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 18_IVP.
- **Decision:**

#### CO-044: Contact time shift never ends if the time offset is NaN

*retail-logic; Common.dll, IVP contact points*

After subtracting the time delta, the second loop adds 1.0 to the offset while it is below zero or unordered; the exit test is `TEST AH,0x1 / JNZ loop`, which also loops for NaN. An offset that is NaN never becomes ordered, so the loop never ends. The first loop, in contrast, exits on unordered.

- **Effect:** A NaN time stamp freezes the physics step in an endless loop.
- **Reached by:** unknown: needs a NaN in the contact's last-recalculation time.
- **A fix would be:** Exit the loop on unordered; risk: none.
- **Where:** src/IVP/ivp_physics/ivp_contact_point.cpp:2101 `IVP_Contact_Point::ShiftTimeStamp`; retail FUN_0635a160 (0635a1d6)
- **Basis:** confidence high: phase 2 retail check and port code read. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 18_IVP.
- **Decision:**

#### CO-045: Removing an absent key from an IVP hash writes through null

*retail-crash; Common.dll, IVP hash tables and active values*

`IVP_VHash::RemoveElem` finds the key and, when it hits an empty slot instead, writes zero to address 0 (`MOV dword ptr [0],0`, `IVP_CoreTrap`). `RemoveActiveFloat` decrements the reference count of the removed value before testing it for null, and the overlap-tree node removal calls the same hash remove on a node that must be present.

- **Effect:** Removing a value that is not in the hash crashes the process.
- **Reached by:** unknown: needs a removal of a key that was never inserted (a bookkeeping bug elsewhere).
- **A fix would be:** Return null for an absent key and test before the decrement; risk: none.
- **Where:** src/IVP/ivp_utility/ivp_vhash.cpp:162 `IVP_VHash::RemoveElem` (retail FUN_06352480, 063524a0); src/IVP/ivp_utility/ivp_active_value.cpp:308 `IVP_U_Active_Value_Manager::RemoveActiveFloat` (retail LAB_06361980); src/IVP/ivp_physics/ivp_ov_element.cpp:820
- **Basis:** confidence high: phase 2 retail check (`mov ecx,[eax+8]; dec ecx; ...; test eax,eax`) and port code read. Recorded so far: in a source comment: yes (source comments); in deviations.md: no. From: phase2/RETAIL_QUIRKS 18_IVP; phase2/RETAIL_QUIRKS 19_IVP; phase9/ivp-engine Suspected issues.
- **Decision:**

#### CO-046: Store hash removal loops forever for an absent key

*retail-logic; Common.dll, IVP hash tables*

The probe loop that looks for the key has no exit other than a match; it advances the probe index and masks it, so a key that is not in the table is searched for endlessly.

- **Effect:** The game or server hangs in the physics step.
- **Reached by:** unknown: needs removal of a key that is not stored.
- **A fix would be:** Stop at an empty slot; risk: none.
- **Where:** src/IVP/ivp_utility/ivp_vhash.cpp:400 `IVP_VHash_Store::RemoveElem`; retail FUN_06352830 (06352842..06352861)
- **Basis:** confidence high: phase 2 retail check and port code read. Recorded so far: in a source comment: yes (source comment "No not-found exit"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 19_IVP.
- **Decision:**

#### CO-053: Removing an absent phantom listener corrupts the listener list

*retail-crash; Common.dll, IVP phantom controller*

There is no not-found test: the count is decremented regardless and the shift starts from index -1, so an absent listener writes `elems[-1] = elems[0]` and shifts the rest down; on an empty list the 16-bit count wraps and the shift walks 0x10000 slots.

- **Effect:** Removing a listener that is not registered corrupts memory or crashes.
- **Reached by:** unknown: needs an unregister of a listener that was not registered.
- **A fix would be:** Return when the listener is not found; risk: none.
- **Where:** src/IVP/ivp_physics/ivp_phantom.cpp:281 `IVP_Controller_Phantom::remove_listener_phantom`; retail FUN_06344260
- **Basis:** confidence high: phase 2 retail check and port code read. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 19_IVP.
- **Decision:**

#### CO-054: Splitting a single-object core reads a deleted core

*retail-crash; Common.dll, IVP real object*

When the old core held only the object being split, it is deleted, and retail still reads `[EBP+0x60]` (the movement state) from the null old-core pointer. The port keeps the null and reads it too.

- **Effect:** Splitting a body out of a core that held only that body crashes.
- **Reached by:** unknown: retail never does it in stock play, so the callers must only split objects out of cores with two or more objects.
- **A fix would be:** Test the old-core pointer for null; risk: none.
- **Where:** src/IVP/ivp_physics/ivp_real_object.cpp:1636 `IVP_Split_Object_From_Core`; callers src/Common/Physics/common_phantom.cpp:358, src/Common/Physics/common_physys_build.cpp:356; retail FUN_06343940 (06343a63, 06343b0c)
- **Basis:** confidence medium: phase 2 retail check and port code read; callers not traced for the one-object case. Recorded so far: in a source comment: yes (source comment "Retail quirk kept"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 19_IVP.
- **Decision:**

### Part 2: Content.dll

#### GA-004: Leader guide target pick reads an empty point list

*retail-crash; content.dll, spawn placement of encounter leaders*

After keeping only the point indices inside the allowed range, the code picks a random element of the vector with `rand * size >> 15` and never tests whether the vector is empty. For an empty vector the index is 0 and the read is of the vector's null data pointer.

- **Effect:** Spawning an encounter whose path has no point near the chosen dock target would crash with a null read.
- **Reached by:** unknown: needs a path object whose point list has no entry in the allowed [First, Last] range; depends on universe data, no stock case was found.
- **A fix would be:** Skip the assignment when `Points` is empty; changes nothing for working data.
- **Where:** src/Content/SpaceSupport/SpawnPlacement.cpp:1428 and :1549 `SetLeaderGuideTargets` (`Points.data()[RandIndex(Points.size())]`); retail FUN_06f63cc0 (06f63e59 dock branch, 06f6458f cruise branch)
- **Basis:** confidence medium: phase 2 listing for both sites; port read now; stock data not scanned. Recorded so far: in a source comment: yes (comment "Retail: not range-checked"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 13_Content.
- **Decision:**

#### GA-005: Base exit and base population use debug-break assertions

*retail-crash; content.dll, base visits and base population*

Retail executes a bare `INT 3` when a player leaves a base without a recorded visit, when the base population still lists the player at base exit, and when a second base population object is constructed. The port uses `__debugbreak()`, which emits the same instruction in every build.

- **Effect:** With no debugger attached, the breakpoint exception is unhandled and the process (game or FLServer) terminates.
- **Reached by:** unknown: needs a BaseExit message for a player with no visit record, or a base-pop that still holds the player; no stock path known.
- **A fix would be:** Replace the assertion by a plain skip; no data risk.
- **Where:** src/Content/Bases/BaseSupport.cpp:310 and :326 `BaseExit` message case; src/Content/Bases/BasePop.cpp:212 `FBasePop::FBasePop`; retail LAB_06eb4ba0 (06eb4dbc, 06eb4dd5), FUN_06eb2870 (06eb291e)
- **Basis:** confidence high: phase 2 dumpbin of the three INT 3 sites, port code read now. Recorded so far: in a source comment: yes (comments "Retail INT3"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 13_Content.
- **Decision:**

#### GA-006: Trade lane messages use the system record before testing it

*retail-crash; content.dll, game support messages for trade lanes*

Both cases look up the star system record and call `FindShip` on it before any null test. TradelaneExit tests the system only after the call (and only when the ship was found); TradelaneEnter never tests it. A null system record is therefore dereferenced.

- **Effect:** A trade lane message for a system that has no record in Content crashes the server.
- **Reached by:** unknown: needs a TradelaneEnter/Exit message with an unknown system id; the server only sends them for loaded systems, so stock play should not reach it.
- **A fix would be:** Test `System` before `FindShip` in both cases.
- **Where:** src/Content/Core/GameSupport.cpp:666 (TradelaneEnter) and :712-714 (TradelaneExit) `System->FindShip`; retail LAB_06efed55 / LAB_06efec50 (06efed1e-06efed2b)
- **Basis:** confidence high: phase 2 listing 06efed1e-06efed2d; port code read now. Recorded so far: in a source comment: yes (comment "Retail: System is tested only after FindShip used it"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 13_Content.
- **Decision:**

#### GA-008: Dock hail timer erases the oldest hail, not its own

*retail-logic; content.dll, comm dock hail handler*

Each hail adds an entry to the list of recent hails and starts a timer whose parameter points at that entry. When any such timer fires the handler erases the list head instead of the entry the parameter points to, and does not test that the list is non-empty.

- **Effect:** Hail entries expire in insertion order regardless of which timer fired; if the list was emptied meanwhile (for example by a system unload), erasing the head of an empty list is an invalid access.
- **Reached by:** unknown: the head erase happens on every hail timer; whether the order mismatch or an empty list is ever visible was not traced.
- **A fix would be:** Erase the entry the parameter points to, or test for an empty list.
- **Where:** src/Content/Comms/Gcs.cpp:3458 `FGcsDockHailHandler::HandleMessage` (TimerExpired); retail LAB_06ee9c10 (06ee9c49)
- **Basis:** confidence medium: phase 2 dumpbin of 06ee9c49; port read now; the list-empty path not traced. Recorded so far: in a source comment: yes (comment); in deviations.md: no. From: phase2/RETAIL_QUIRKS 13_Content.
- **Decision:**

#### GA-009: NPC lookup by name reads the entry before testing it

*retail-crash; content.dll, mission object NPC lookup*

Both loops compare the nickname of each NPC map value with the label and only afterwards test whether the value is null. A null map value is dereferenced by the compare.

- **Effect:** A mission NPC record with a null pointer crashes the name lookup.
- **Reached by:** unknown: needs a null NPC pointer in the mission's NPC map; the maps are filled with created ships so stock play should not produce one.
- **A fix would be:** Test the value before reading its nickname.
- **Where:** src/Content/Missions/MissionObject.cpp:1183 `FMissionObject::FindNpcByName` and :1209 `FMissionObject::FindFormationNpc` (stricmp on `It->second->Nickname`); retail FUN_06f15710 (06f1574d, null test at 06f15777), FUN_06f15840 (06f158a3, 06f158d9)
- **Basis:** confidence medium: phase 2 listing; port read now. Recorded so far: in a source comment: yes (comment "Retail: the nickname is read before the null test"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 14_Content.
- **Decision:**

#### GA-022: Trade lane ship lookups use find results without testing

*retail-crash; content.dll, system info trade lane records*

Each function looks up the lane for a ring id with a map find and reads the node's value without a test. For a missing ring the read is of the map's end (head) node, and the order function maps the null result to a null lane.

- **Effect:** A ring id that has no lane (for example a message for a ring of another system) reads a bogus lane pointer and crashes or corrupts the ship list.
- **Reached by:** unknown: needs a ring id outside the lane table; trade lane messages from the server only name real rings.
- **A fix would be:** Return early when the ring is not found.
- **Where:** src/Content/Universe/SystemInfo.cpp:1569 `FSystemInfo::AddTradeLaneShip`; :2150 `FSystemInfo::GetTradeLaneRingOrder`; :2221 `FSystemInfo::GetTimeSinceLaneLeave`; also :1577-1583 `FSystemInfo::RemoveTradeLaneShip`; retail 06f78110, 06f77b40, 06f78070
- **Basis:** confidence medium: phase 2 listing for the three functions; port read now. Recorded so far: in a source comment: yes (comments "not tested, as retail"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 15_Content.
- **Decision:**

#### GA-023: Removing a random mission player uses the state after a null test

*retail-crash; content.dll, random mission object*

The player state is found and tested only around `SetFlags`; the following `CountRandomMissionAborted` / `CountRandomMissionFailed` and `EndLiveMission` calls use the same pointer untested. The map erase of an unchecked find result is the port's documented erase-by-key deviation.

- **Effect:** Removing a player whose state record is gone crashes the server.
- **Reached by:** unknown: needs a player id without a content player state; the callers pass players that are in the mission.
- **A fix would be:** Return when the state is null.
- **Where:** src/Content/RandomMissions/RandomMissionObject.cpp:322-1221 `FRandomMissionObject::RemoveMissionPlayer`; retail 06f4c830
- **Basis:** confidence medium: phase 2 listing; port read now. Recorded so far: in a source comment: yes (comment); in deviations.md: no. From: phase2/RETAIL_QUIRKS 15_Content.
- **Decision:**

### Part 2: RendComp.dll

#### EN-001: Triangle-mesh centre is the first vertex, or zero after the sphere

*retail-logic; RendComp, triangle-mesh archetype (IRenderComponent GetCentroid)*

The loop that is meant to sum all vertex positions reads the same three floats on every pass because the pointer into the vertex array is never advanced; after dividing by the vertex count the result is the first vertex. The cache is tested with bit 0x2 (the "bounding sphere cached" bit) but a computed centre is recorded in bit 0x8, which nothing tests. So once `GetSphere` has run, `GetCenter` returns the stored centre field without computing it (zero unless a clone copied one), and before that it recomputes the first-vertex value on every call.

- **Effect:** Anything that asks a triangle-mesh archetype for its centroid gets the position of its first vertex, or (0,0,0) after the bounding sphere has been taken, instead of the average of the vertices.
- **Reached by:** unknown: needs a caller of IRenderComponent GetCentroid (slot at LAB_06c219a0) on a triangle-mesh handle; not found in src.
- **A fix would be:** advance the point pointer in the summing loop and test the same bit that is set; risks changing bounds that data may have been tuned to.
- **Where:** src/RendComp/TriMeshArchetype.cpp:1881 `FTriMeshArch::GetCenter`, loop at 1898, cache bit at 1907; retail FUN_06c25d40 (loop 06C25DA8..06C25DC6, cache test 06C25D56, `or 8` at 06C25DFC)
- **Basis:** confidence high: read FUN_06c25d40 disassembly (cache test, loop, `or edx,8`) and the port function. Recorded so far: in a source comment: yes (source comment at TriMeshArchetype.cpp:1876); in deviations.md: no. From: phase2/RETAIL_QUIRKS 24_render (GetCenter); phase6/render (GetCenter bit).
- **Decision:**

#### EN-002: Mesh clipping averages the wrong UV component

*retail-logic; RendComp, triangle-mesh plane split (clipping)*

When a triangle that straddles the clip plane gets new vertices, the second component of the interpolated texture coordinate is computed from element [2] of the two source UVs (an 8-byte UV has only [0] and [1]), so it reads the next field of the vertex record. The normal of a new vertex is also taken from the position midpoint buffer rather than interpolated from the normals.

- **Effect:** Clipped meshes would get a wrong V coordinate and wrong normals on the cut vertices, if the split were ever used.
- **Reached by:** unknown: only reachable through IRenderComponent SplitByPlane on a triangle mesh; no caller in src.
- **A fix would be:** read element [1] and interpolate the normal; changes output compared to retail.
- **Where:** src/RendComp/TriMeshArchetype.cpp:2782 `FTriMeshGroup::ClipStraddling` (midpoint buffers `MidTex0` / `MidTex1`); retail FUN_06c27cc0 (06C2828A, 06C2831D)
- **Basis:** confidence high: phase 2 compared FUN_06c27cc0 instructions; the port still has the same reads. Recorded so far: in a source comment: yes (source comment at 2720); in deviations.md: no. From: phase2/RETAIL_QUIRKS 24_render (ClipStraddling).
- **Decision:**

#### EN-003: Material swap on a mesh face group releases twice, adds twice

*retail-crash; RendComp, triangle-mesh face group material*

Replacing a group's material calls Release on the old material, then reads the group's material pointer again (still non-null) and calls Release a second time before clearing it. The new material is AddRef'd once when stored and a second time unconditionally. So the old material loses two references and the new one gains two.

- **Effect:** If the group held the only reference the first Release destroys the old material and the second Release is a use after free; otherwise the old material is over-released and the new one leaks a reference, so a shared material can be freed while still in use.
- **Reached by:** unknown: needs a caller of IRenderComponent SetFaceGroupMaterial (face-group edit path); not found in src.
- **A fix would be:** release once and AddRef once.
- **Where:** src/RendComp/TriMeshArchetype.cpp:874 and 887 `FTriMeshArch::SetFaceGroupMaterial`; retail LAB_06c22880 (second `call [ecx+8]` on the re-read group, unconditional `call [edx+4]` at 06C22922)
- **Basis:** confidence high: phase 2 read the retail sequence; port code at 866..900 does the same. Recorded so far: in a source comment: yes (comment at 866); in deviations.md: no. From: phase2/RETAIL_QUIRKS 24_render (SetFaceGroupMaterial).
- **Decision:**

#### EN-004: Mesh plane split writes past its strip-to-list buffer

*retail-crash; RendComp, triangle-mesh plane split*

A triangle strip of n indices is converted to a triangle list into a buffer of (n-2)*2 bytes, but up to three indices are written per source triangle, 3*(n-2)*2 bytes in total.

- **Effect:** For a strip with more than two triangles the conversion writes past the allocation and corrupts the heap.
- **Reached by:** unknown: only on the IRenderComponent SplitByPlane path, which has no caller in src.
- **A fix would be:** allocate 3*(n-2) indices; no risk beyond more memory.
- **Where:** src/RendComp/TriMeshArchetype.cpp:349 `FTriMeshArch::SplitByPlane` (strip conversion buffer); retail FUN_06c24d00 (`add ebp,-2; lea ecx,[ebp+ebp]; push ecx; call new`)
- **Basis:** confidence high: read the allocation and write loop in the port, retail instruction quoted in phase 2. Recorded so far: in a source comment: yes (comment); in deviations.md: no. From: phase2/RETAIL_QUIRKS 24_render (SplitByPlane); phase2/LEFT_OPEN 24_render.
- **Decision:**

#### EN-006: Removing a mesh face group never frees the group

*retail-leak; RendComp, triangle-mesh archetype*

The group pointer is erased from the list but the group object (its vertex, index and material references) is not deleted. The function also erases at the given index with no range test.

- **Effect:** Each removed face group leaks its memory and material reference; an out-of-range index corrupts the list.
- **Reached by:** unknown: needs a caller of IRenderComponent RemoveFaceGroup.
- **A fix would be:** delete the group before erasing and test the index.
- **Where:** src/RendComp/TriMeshArchetype.cpp:833 `FTriMeshArch::RemoveFaceGroup`; retail FUN_06c227a0
- **Basis:** confidence high: phase 2 compared FUN_06c227a0; port code read. Recorded so far: in a source comment: yes (comment at 828); in deviations.md: no. From: phase2/RETAIL_QUIRKS 24_render (RemoveFaceGroup).
- **Decision:**

### Part 2: EngBase.dll

#### EN-042: Animation event maps are never loaded

*retail-logic; EngBase, animation script loader*

The entry for a map file is skipped when its name begins with "Event map" (outer `strncmp != 0` test) and the inner branch that would load an event map requires the same prefix, so it never runs.

- **Effect:** Event maps in animation scripts are ignored; nothing is built for them.
- **Reached by:** unknown: depends on whether any stock animation script has an "Event map" entry.
- **A fix would be:** invert the outer test.
- **Where:** src/EngBase/EngBaseAnim.cpp:133 and 150 `FAnimNameEntry::LoadScriptMaps`; retail FUN_06611440
- **Basis:** confidence high: phase 2 compared FUN_06611440; code read. Recorded so far: in a source comment: yes (comment at 149); in deviations.md: no. From: phase2/RETAIL_QUIRKS 27_engine (LoadAnimScriptMaps).
- **Decision:**

### Part 2: SoundStreamer.dll

#### EN-040: Creating a stream without a file system measures a null name

*retail-crash; SoundStreamer, stream creation*

When the caller gives no file system, the streamer creates one rooted at the path and then passes a null name to the stream handle constructor, which measures it with strlen. The port has an extra test that returns null when the path is null.

- **Effect:** Streams created without a file system fault in retail and in the port.
- **Reached by:** unknown: the one caller passes `DALib::Data` as file system; null only if that global is unset.
- **A fix would be:** use the path as the name.
- **Where:** src/SoundStreamer/SoundStreamer.cpp:1640 `FSoundStreamer::CreateStream`; retail FUN_06ef1200 (06ef123e `repne scasb`, EDI=0 at 06ef3118)
- **Basis:** confidence high: retail disassembly read in phase 2; code read. Recorded so far: in a source comment: yes (comment at 1613); in deviations.md: no. From: phase2/RETAIL_QUIRKS 27_engine (CreateStream).
- **Decision:**

### Part 2: ReadFile.dll

#### EN-037: Directory search on a plain directory file system always fails

*retail-logic; ReadFile, plain directory file system*

The test of the path-join result is inverted: a successful join sets error 0xA1 and returns -1; only a failed join proceeds to FindFirstFileA, whose result is tested against 0 rather than INVALID_HANDLE_VALUE.

- **Effect:** Enumerating a directory through this file system never works for a pattern that joins, and a failed join with an invalid find handle returns that handle as success.
- **Reached by:** unknown: the stock enumerations go through the UTF file systems; a caller on a directory-backed file system would trigger it.
- **A fix would be:** invert the test and compare with INVALID_HANDLE_VALUE.
- **Where:** src/ReadFile/ReadFile.cpp:1895 `FDosFileSystem::FindFirst`; retail LAB_06b75360 (06B753AD, `test eax,eax; je`)
- **Basis:** confidence high: phase 2 read FUN_06b75420 return values and the branch; code read. Recorded so far: in a source comment: yes (comment at 1887); in deviations.md: no. From: phase2/RETAIL_QUIRKS 27_engine (FindFirst).
- **Decision:**

#### EN-038: Nested file system creation overwrites the singleton's root path

*retail-logic; ReadFile, file system creation*

In the nested-parent branch the new child's path and flags are written to the singleton (`this`) instead of the new child, and the child is used with no null test.

- **Effect:** Creating a nested child replaces the singleton's root path; the child's own path stays unset.
- **Reached by:** unknown: needs a creation descriptor with a parent (the not-"DOS" path of `CreateRelative`).
- **A fix would be:** write to the child.
- **Where:** src/ReadFile/ReadFile.cpp:1802 `CreateOnSingleton`; retail 06B748A8..06B748B6 and 06B7484C
- **Basis:** confidence high: phase 2 read the retail stores; code read. Recorded so far: in a source comment: yes (comment at 1796); in deviations.md: no. From: phase2/RETAIL_QUIRKS 27_engine (CreateOnSingleton).
- **Decision:**

## 3. Where the port differs from retail and no deviation is recorded

The port does something retail does not, or lacks something retail does, and `docs/deviations.md` has no entry for it. Each needs one of two decisions: bring the port to retail, or keep the difference and record it.

### Part 3: freelancer.exe

#### CA-007: Write-only font atlas flag is not stored

*port-differs; freelancer.exe, font atlas*

On a failed size check retail stores 1 into the global byte DAT_00616698. The port omits the store.

- **Effect:** None: no instruction in freelancer.exe reads the byte (the export has only that one reference).
- **Reached by:** stock game, rare: whenever the text size check fails.
- **Where:** src/freelancer/Client/Common/Fonts/font_atlas.cpp:292 (comment) in the atlas draw path; retail 0041288e `mov byte ptr [00616698h],1`
- **Basis:** confidence high: searched `references/ghidra_export/freelancer.exe.asm` for 00616698, one hit (the store). Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 01_freelancer (font_atlas DAT_00616698).
- **Decision:**

#### CA-008: Ship companion constructor clears a field retail leaves uninitialised

*port-differs; freelancer.exe, client archetype companion for ships*

The port zeroes the dword at +0x54 of the ship companion, retail leaves it as the allocator returned it.

- **Effect:** None observable: only `Inherit` copies the field and nothing reads it.
- **Reached by:** never: nothing reads the field.
- **Where:** src/freelancer/Client/Common/client_cliobj.cpp:1804 `FCliShip::FCliShip` (`Pad54(0)`); retail factory case 3 leaves +0x54 as allocated
- **Basis:** confidence high: phase 2 note (nothing reads it); `Pad54` appears only at the constructor and in `Inherit`. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/LEFT_OPEN 01_freelancer (FCliShip ctor zeroes Pad54).
- **Decision:**

#### CA-032: Chat input channel table is zeroed by the port, untested by both

*port-differs; freelancer.exe, NeuroNet chat (target input line)*

Retail's constructor does not initialise the table pointer and three flags (+0x530..+0x539); `Create` sets the table only when the global channel table exists. The port zeroes them. `NextTarget` and `PrevTarget` read the table with no null test in both versions.

- **Effect:** If the global chat channel table is missing when the input line is created, retail uses an uninitialised pointer when the player presses the target switch key (crash or garbage); the port uses null (crash).
- **Reached by:** unknown: needs the input line created before the channel table exists; the normal start order creates the table first.
- **A fix would be:** Test `Table` in both functions.
- **Where:** src/freelancer/Client/NeuroNet/Chat/chat_text_input.cpp:253 `ChatTextInputDisplay::ChatTextInputDisplay` (`Table(nullptr)` and the other members); :389 `NextTarget`; :445 `PrevTarget`; retail FUN_0046be40, FUN_0045e800, FUN_0045e940
- **Basis:** confidence medium: phase 2 retail check (no null test) and the port constructor comment; the creation order was not traced. Recorded so far: in a source comment: yes (source comments); in deviations.md: no. From: phase2/RETAIL_QUIRKS 04_freelancer (chat_text_input NextTarget / PrevTarget).
- **Decision:**

#### CA-034: Nav map zone outlines are not ported

*port-differs; freelancer.exe, NeuroNet nav map (zone outlines)*

Retail's function draws the outline of every zone only when the byte at +0x898 is set. The port has an empty body after the flag test. The only store to that byte in the exe is the constructor's zero (0048e337).

- **Effect:** None: the flag is never set, so retail never draws the outlines either.
- **Reached by:** never.
- **Where:** src/freelancer/Client/NeuroNet/NavMap/nn_navmap_draw.cpp:2501 `NeuroNetNavMap::DrawZoneOutlines`; flag `bDrawZoneOutlines` (nn_navmap.cpp:233); retail FUN_0049aa30
- **Basis:** confidence high: phase 2 retail check; searched the exe export for stores to +0x898 (only the constructor and two other classes). Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/RETAIL_QUIRKS 04_freelancer (DrawZoneOutlines); phase2/LEFT_OPEN 04_freelancer (DrawZoneOutlines).
- **Decision:**

#### CA-035: Costume copy has no bound on the accessory count

*port-differs; freelancer.exe, character select (player comm and base costumes)*

The copy reads the accessory count from the source costume and copies that many accessory ids, though the costume holds eight. The two costumes are back to back as in retail (comm then base, 0x34 bytes each), so a ninth id writes the count over itself and later ones run from the comm costume into the base one. After the base costume the port's next global is not the one retail has (retail: unknown globals at 0x67294c..0x67295f).

- **Effect:** A costume with more than eight accessories corrupts the next costume, and an over-long base costume corrupts whatever the compiler placed after the pair in the port, not the same data as retail.
- **Reached by:** network input: the count comes from the server's character info. A stock server never sends more than eight.
- **A fix would be:** Clamp the count to eight.
- **Where:** src/freelancer/Client/Core/player_state.cpp:110-122 `CopyCostume`; retail FUN_004c3d20 / FUN_004c3d80
- **Basis:** confidence high: phase 2 note; read the struct (`Costume` 0x34, ids at +0x10, count at +0x30) and the loop. Recorded so far: in a source comment: yes ("Retail: no clamp"); in deviations.md: no. From: phase2/BEHAVIOUR_CHANGES 02_freelancer (CopyCostume); phase2/LEFT_OPEN 02_freelancer (player_state over-long costume).
- **Decision:**

#### CB-002: Key list loader indexes group array with -1 or unbounded group number

*port-differs; freelancer.exe, NeuroNet options page, key map list*

Reading `name` inside a [Group] block stores into `GroupNameIds[Group]` with `Group` reset to -1 and only set when `group_num` has been read, and with no upper bound. A `name` line before `group_num` writes the dword at +0x828 (just before the array); a group number above 2 writes past it. Retail also leaves `Group` uninitialised for [Key] blocks that precede the first [Group] block; the port initialises it to 0, so it does not reproduce whatever retail would use there.

- **Effect:** With a key list file whose keys are not in the expected order the page object is corrupted (the neighbouring member is overwritten), most likely a broken key-map page or a crash when it is opened. With the stock key list the order is fine.
- **Reached by:** modded or bad data: a custom keylist ini with `name` before `group_num`, a group number above 2, or [Key] before [Group].
- **A fix would be:** Bound-check the group number (0..2) before the store and start `Group` at a defined value; risk: none for valid files.
- **Where:** src/freelancer/Client/NeuroNet/nn_preferences.cpp:1587 `NnPreferences::LoadKeyList` (group name store), :1576 (Group initial value); retail FUN_004af230
- **Basis:** confidence medium: read the port loop and the retail anchor cited by phase 2 (retail check was done there); did not re-read the retail function. Recorded so far: in a source comment: yes (source comment "Retail: no bound; in deviations.md: Group -1 hits +0x828"); no. From: phase2/RETAIL_QUIRKS 05_freelancer.
- **Decision:**

#### CB-033: Star glow and lens loaders keep null tests retail does not have

*port-differs; freelancer.exe, star sphere*

The four loaders return failure for a null path or nickname and the nickname compare also tests the read string; the corona factor returns 0 for a null body; `BakeCorona` returns 0 when `this` is null. Retail opens the file and compares the strings at once, and its corona factor and `BakeCorona` have no tests (checked in the listings: the loaders go straight to `open`, `FUN_0050d930` starts storing into ECX).

- **Effect:** Nothing for valid data. With a null argument retail would crash where the port returns quietly.
- **Reached by:** never: the callers pass the ini path and strings read from the star ini.
- **A fix would be:** Remove the tests to match retail (only the this-test of the phase 7 sweep was removed); risk: a crash where there is none now.
- **Where:** src/freelancer/Client/Space/Environment/star_sphere.cpp:2092, :2169, :2383, :2470 (`IniPath == nullptr || Nickname == nullptr`) in `FStarGlowDesc::LoadFromIni`, `FSunEffectBody::LensGlowLoadFromIni`, `FStarFxChild40::LensFlareLoadFromIni`, `FStarFxChild40::SpinesLoadFromIni`; :292 `SunBodyComputeCoronaFactor`; :2572 `FSunEffectBody::BakeCorona`; retail FUN_0050c950, FUN_0050d420, FUN_0050f3a0, FUN_0050fba0, FUN_0050f2a0, FUN_0050d930
- **Basis:** confidence high: read the retail prologues of the five functions and the port. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/LEFT_OPEN 08_freelancer; phase7/client-space Null tests dropped.
- **Decision:**

#### CB-034: Lens flare bead and spine vectors grow differently from retail

*port-differs; freelancer.exe, star sphere lens flare*

Retail uses the VC6 vector insert, whose new capacity is size plus the larger of size and one (1, 2, 4, ...). The port starts at four and doubles, with hand-written copy loops. Each bead is a separate heap block and the bead pointer list is sorted by pointer address afterwards, as in retail, so the order depends on where the allocator puts blocks.

- **Effect:** The draw order of lens flare beads depends on heap addresses and can differ from retail's for the same ini. The beads are additive highlights, so the difference is a barely visible change.
- **Reached by:** stock game: any star with a lens flare.
- **Where:** src/freelancer/Client/Space/Environment/star_sphere.cpp:2324 `FlarePushBead` and :2359 `SpinesPushElem` (growth), :2457 `FStarFxChild40::LensFlareLoadFromIni` (sort); retail FUN_00537260, FUN_005126f0, FUN_00512b00
- **Basis:** confidence medium: read the retail grow code in FUN_00537260 and the port; the sort and the address order were not run. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/LEFT_OPEN 08_freelancer.
- **Decision:**

#### CB-040: ClearEquipFx keeps null tests that retail lacks

*port-differs; freelancer.exe, client equipment effects*

The port returns when the effect list sentinel is null and tests every node, wrapper, previous and next pointer; retail dereferences all of them. The wrappers are deleted through `DeleteEquipFxWrapper` rather than a virtual call with argument 1.

- **Effect:** Nothing for a valid list; retail would fault on a null sentinel.
- **Reached by:** never.
- **A fix would be:** Remove the tests to match retail; risk: a crash where there is none now.
- **Where:** src/freelancer/Client/Space/Effects/client_equip_fx.cpp:3106 `FClientGameobj::ClearEquipFx`; retail FUN_00533080
- **Basis:** confidence medium: read the port and the retail function. Recorded so far: in a source comment: no; in deviations.md: no. From: phase7/client-space Null tests dropped.
- **Decision:**

#### CB-049: Comm voice and comm window constructors zero bytes retail leaves alone

*port-differs; freelancer.exe, HUD comm window*

The port zeroes padding bytes and the voice iterator at +0x34 that retail's constructor does not write ("Retail leaves +0x34 unset"; "port-only: retail never writes +0x14..+0x23"). The classes use a port layout with `std::vector` members.

- **Effect:** None visible: the bytes are never read before being written.
- **Reached by:** stock game: HUD creation.
- **Where:** src/freelancer/Client/Space/HUD/hud_comm.cpp:393 `FCommVoice::FCommVoice` (pad bytes, `Cursor(0)`) and :696 `FCommWindow::FCommWindow` (pad bytes, `Pad4f`, `memset(Unknown14...)`); retail FUN_004ca690
- **Basis:** confidence medium: read the port constructors; retail stores per phase 2. Recorded so far: in a source comment: yes (source comments); in deviations.md: no. From: phase2/LEFT_OPEN 06_freelancer.
- **Decision:**

#### EN-063: Instance maps keyed by pointer compare unsigned, retail signed

*port-differs; freelancer client (part cache), RendComp instance maps*

The saved LOD map is keyed by `void*`, ordered as unsigned values; retail's map is keyed by signed long.

- **Effect:** Iteration order of the replayed LOD settings differs only for negative ids, which are never saved.
- **Reached by:** never.
- **A fix would be:** key by long.
- **Where:** src/freelancer/Client/Common/Graphics/part_cache.h:104 `FRendererLodMap` (`std::map<void*, int>`); src/RendComp/RenderPlugin.h:45 `InstanceMap`; retail std::map<long,int>
- **Basis:** confidence medium: header comment states the retail key type. Recorded so far: in a source comment: yes (header comment); in deviations.md: no. From: phase5/engine-iface Suspected issues (FRendererLodMap).
- **Decision:**

### Part 3: Common.dll

#### CO-004: Behaviour and idea constructors zero fields retail leaves unset

*port-differs; Common.dll, AI behaviours and ideas*

Retail's constructors for these classes install the vtables and write only some fields, leaving the rest as whatever the heap block held. The port initialises every field to zero (or a defined default) so that it behaves deterministically. The owner's rule for retail uninitialised values is to reproduce them as zero.

- **Effect:** None observable in normal play; the unset fields are written before first use (OnEngage, SetWatchAnd..., SetContext), so retail's garbage never matters.
- **Reached by:** never: the fields are written before they are read.
- **Where:** src/Common/AI/Behaviors/common_drasticevadebehavior.cpp:19 `DrasticEvadeBehavior::DrasticEvadeBehavior` (+0x2c); src/Common/AI/Behaviors/common_itlbehavior.cpp:15 `InstantTradeLaneBehavior::InstantTradeLaneBehavior` (every own field); src/Common/AI/Ideas/common_matchthrottleidea.cpp:51 `MatchThrottle2Idea::MatchThrottle2Idea` (+0x28, +0x4c, +0x50); retail FUN_062c8730, FUN_062cee50, FUN_062d5aa0
- **Basis:** confidence medium: constructor bodies and comments read; retail bodies per phase 2 notes only. Recorded so far: in a source comment: yes (source comments "retail leaves ... the port zeroes"); in deviations.md: no (the deviations.md "Universe: uninitialised retail stack values" section covers a different loader). From: phase2/RETAIL_QUIRKS 09_Common ("Already marked as retail"); phase2/LEFT_OPEN 09_Common.
- **Decision:**

#### CO-005: Ray-cast scratch points are zeroed instead of left uninitialised

*port-differs; Common.dll, AI ray and capsule tests*

Retail passes a two-point stack scratch to the slab clipper and then copies from it even when the clipper reported no hit (box case with a NaN or zero ray direction; capsule case with no valid parameter). Those reads see uninitialised stack. The port starts both scratches at zero.

- **Effect:** Where retail would hand the caller a garbage hit point, the port hands back the zero vector (or the origin-relative zero point); a caller that ignores the false return never notices.
- **Reached by:** stock game, rare: needs a degenerate ray (zero-length direction) or no valid intersection parameter whose result is still used.
- **Where:** src/Common/AI/common_airaycast.cpp:382 `RayTransformedBoxNearestHit` (HitPoints); src/Common/AI/common_airaycast.cpp:660 `RaySegmentCapsuleFirstHit` (Points); retail FUN_062dfd80 caller, FUN_062e0e10 caller
- **Basis:** confidence high: both statements and the comments read; the zero-fill is the owner's stated policy for retail UB. Recorded so far: in a source comment: yes (source comment "RETAIL UB ... the port zero-fills"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 09_Common ("Already marked as retail").
- **Decision:**

#### CO-010: Scanner and countermeasure updates test flag constants as immediates

*port-differs; Common.dll, equipment (scanner, countermeasure dropper)*

Retail loads the bit to test from the exported constants `CObject::NO_SCANNER` (at 0x0639e52c, value 4) and `CObject::NO_COUNTERMEASURE_AI` (0x0639e538, value 0x20); the instruction at 0629f719 is `TEST dword ptr [0x0639e52c],ECX`. The port tests against the literals 4 and 0x20.

- **Effect:** None unless some module changes the exported constants, which no module does.
- **Reached by:** never.
- **A fix would be:** Name the constants (changes the compiled code); optional.
- **Where:** src/Common/Equipment/common_cescanner.cpp:308 `CEScanner::Update`; src/Common/Equipment/common_cedroppers.cpp:102 `CECounterMeasureDropper::Update`; retail .text:0629f719, .text:0629a33a
- **Basis:** confidence high: the retail instruction at 0629f719 was read in the export listing. Recorded so far: in a source comment: yes (header common_cobject.h:171 records the addresses); in deviations.md: no. From: phase6/common-rest Suspected issues.
- **Decision:**

#### CO-013: Equipment traversal rescans the list instead of stepping a list node

*port-differs; Common.dll, equipment manager*

Retail's traverser stores the list node and steps to its neighbour. The port stores the equipment pointer and rescans from the start of the list past that pointer. The results are the same while the list is not changed between calls.

- **Effect:** If the equipment returned last is erased between two calls, retail steps through the freed node (undefined behaviour), while the port ends the walk.
- **Reached by:** stock game, rare: a traversal that removes equipment (for example by destroying it) while walking.
- **Where:** src/Common/Equipment/common_cequip.cpp:67 `NextMatching`; :93 `PrevMatching`; retail Traverse 0629b440, ReverseTraverse 0629b540
- **Basis:** confidence high: phase 2 compared against the retail steps `[node]` / `[node+4]`; port code read. Recorded so far: in a source comment: yes (source comment "Deviation: retail keeps the list node"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 10_Common.
- **Decision:**

#### CO-014: Launcher barrel count is capped at eight, retail reads past the array

*port-differs; Common.dll, equipment (launcher and gun)*

The count of bound barrels is the length of the run of barrel entries whose engine index is not -1. Retail has no upper bound; with all eight entries bound it reads past the barrel array into the following members (the gun's yaw joint) until it finds a -1. The port stops at eight.

- **Effect:** A launcher with eight barrels reports 8 in the port; retail reports 8 plus however many following dwords are not -1, which gives wrong power use, firing counts and ammunition checks.
- **Reached by:** modded or bad data: stock launchers have at most a few barrels.
- **Where:** src/Common/Equipment/common_celauncher.cpp:45 `CountLauncherBarrels`; retail 06299f60, 06299580, 06299630
- **Basis:** confidence high: phase 2 retail loop `CMP [ECX+0x34],-1` with no bound; port code read. Recorded so far: in a source comment: yes (source comment "Deviation: retail has no upper bound"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 10_Common.
- **Decision:**

#### CO-022: Costume read from a network buffer can overrun the accessory array

*port-differs; Common.dll, marshal buffer*

The loop that reads the accessory ids is bounded by the accessory count that was just read, the count lives next to the eight-entry id array, and the bound is read again each pass. A count above eight makes the loop write past the ids, onto the count itself and beyond. The port reproduces this overrun but differs in two ways: the local costume is zeroed first and a short read keeps zero, where retail leaves stack garbage and stores the hidden return pointer for the first five dwords.

- **Effect:** A packet with a costume that claims more than eight accessories writes into the stack of the receiving code and can crash the client or server.
- **Reached by:** network input: any peer or save data with a costume whose count field is above eight.
- **A fix would be:** Clamp the count to eight while reading; risk: none for valid data.
- **Where:** src/Common/Core/common_marshalbuffer.cpp:585 `MarshalBuffer::get_Costume`; retail 06313680
- **Basis:** confidence high: port code read; retail loop per phase 2 (bound re-read every pass). Recorded so far: in a source comment: yes (with the deviation); in deviations.md: no. From: phase2/RETAIL_QUIRKS 10_Common.
- **Decision:**

#### CO-031: Ini reader join buffer is 0x1000 bytes, retail's is 0x100 and overruns

*port-differs; Common.dll, ini reader*

When a binary ini value has several parameters, the reader joins them with ", " into a buffer. Retail's buffer holds 0x100 characters and is filled with an unbounded string append, so a longer joined value overruns into the following member and past the object. The port uses a 0x1000-byte buffer and bounded appends, which also moves the `bBini` member from +0x1564 to +0x2464 and changes the object size.

- **Effect:** Retail corrupts memory when a joined value is 256 characters or longer; the port truncates only beyond 4096. The shifted layout breaks nothing because every user of the reader is rebuilt from the same header.
- **Reached by:** modded or bad data: a binary ini value whose joined parameters exceed 255 characters.
- **Where:** src/include/common_ini.h:493 `INI_Reader` (`JoinChars`); src/Common/Ini/common_ini.cpp:456 `INI_Reader::FBiniFile::JoinParams`; retail ctor 0630f660, join at +0x1464
- **Basis:** confidence high: phase 2 retail layout check (zeroing to +0x145c, `bBini` at +0x1564) and header read. Recorded so far: in a source comment: yes (header comment "Deviation"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 12_Common.
- **Decision:**

#### CO-032: Display list text comparison never advances past the first run of the second list

*port-differs; Common.dll, rich text display lists*

Retail's comparison of the text of two display lists leaves the cursor in the second list on the text node once it found one, so every refill rereads the same run, and its end test for the second list compares the cursor with the first list's sentinel. As a result two equal names compare as -1, not 0. The port reproduces this, but adds a stop at the second list's own sentinel, where retail would read the uninitialised payload of that sentinel.

- **Effect:** The character list in the client's character selection sorts names with a comparison that never reports equality and that depends on how many text runs each name has.
- **Reached by:** stock game: every sort or lookup that uses this function.
- **A fix would be:** Advance the second cursor after consuming a run; risk: changes the ordering of names.
- **Where:** src/Common/Text/common_renderdisplaylist.cpp:419 `lex_compare`; users src/freelancer/Client/Interface/Pages/page_character_select.cpp:97, :105, :131; retail 0632a020 (0632a0ba..0632a0be, 0632a0fc, 0632a116)
- **Basis:** confidence high: phase 2 retail check and port code read. Recorded so far: in a source comment: yes ("Two retail quirks reproduced"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 12_Common.
- **Decision:**

#### CO-034: Group feelings setter has an endless relation loop in retail

*port-differs; Common.dll, reputation*

Retail's loop that inserts the relation entries has no counter: after the zero test it jumps back unconditionally, so any count above zero reads past the array until it faults. Retail survives because the only caller is the client's handler for the SETGROUPFEELINGS packet, which server.dll never sends. The port stops after `Count` entries. A new group is created with an empty nickname, and retail copies garbage into its id fields, where the port stores zero.

- **Effect:** None in stock play; a modded server that sent the packet would crash a retail client and make a port client apply the feelings.
- **Reached by:** network input: only a server that sends SETGROUPFEELINGS.
- **Where:** src/Common/Reputation/common_reputation.cpp:427 `Reputation::set`; retail 0631f260 (loop 0631f3b0..0631f3d1); only importer freelancer FUN_0053da90
- **Basis:** confidence medium: phase 2 traced the callers in the retail listings; not re-traced. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase2/LEFT_OPEN 12_Common.
- **Decision:**

#### CO-055: Friction system split releases an underfull record twice in retail

*port-differs; Common.dll, IVP friction list manager*

In the two branches that handle an underfull manager, retail calls `release_object_hash_entry` (FUN_06347d50, which unregisters, clears and deletes the friction record) and then runs the clear-and-delete sequence on the same record again, freeing it twice. The port releases it once.

- **Effect:** Retail frees a block twice whenever a friction group is split and one half is left with fewer than two cores, which can corrupt the heap; the port does not.
- **Reached by:** stock game, rare: a friction group that splits into a single-core remainder.
- **Where:** src/IVP/ivp_collision/ivp_listmanager_topology.cpp:197 `IVP_ListManager::SplitOffCoreGroup`; retail FUN_06355890 (06355afc..06355b2e, 06355b4e..)
- **Basis:** confidence high: the retail listing was read (06355afc `CALL 06347d50` followed by the clear and `CALL 06391d5a` on the same register). Recorded so far: in a source comment: yes (source comment "DEVIATION (retail double free)"); in deviations.md: no. From: phase5/ivp Suspected issues.
- **Decision:**

#### CO-056: Rotation inertia scratch is zeroed where retail uses uninitialised stack

*port-differs; Common.dll, IVP real object*

For an object that is neither polygon nor ball, retail traps (INT3) and then runs the inertia calculation on uninitialised stack. The port traps and then uses a zero scratch.

- **Effect:** For such an object the debugger breaks; without a debugger retail computes inertia from garbage, the port from zero.
- **Reached by:** never: only polygons and balls exist.
- **Where:** src/IVP/ivp_physics/ivp_real_object.cpp:1276 `IVP_Real_Object::init_core_rest_state_and_damping` (the `ScaleScratch` else branch); retail 06345c78
- **Basis:** confidence high: both branches read. Recorded so far: in a source comment: yes; in deviations.md: no. From: phase5/locals-common Suspected issues.
- **Decision:**

#### CO-060: Trig helper note says arguments are exact but the step now runs in 64-bit precision

*port-differs; Common.dll, IVP simulation (x87 helpers)*

With the 64-bit precision control now in force for the whole physics step, a retail value that stays in an x87 register at 64 bits is held by the port as a `double` (53 bits) before the trig instruction. The header note says a PC-rounded value "a double holds exactly", which is no longer true inside the simulation.

- **Effect:** Last-bit differences (about 11 bits) in angles that come out of trig calls inside the physics step compared with retail; no visible effect.
- **Reached by:** stock game: every trig call inside the step.
- **A fix would be:** Not possible without 80-bit values in the port.
- **Where:** src/include/x87_trig.h:30 (note); src/IVP/ivp_physics/ivp_environment.cpp:951 `simulate_variable_time_step`
- **Basis:** confidence medium: logic from the sweep's own note; not measured. Recorded so far: in a source comment: partial (the header states the double convention); in deviations.md: no. From: phase2/LEFT_OPEN 19_IVP.
- **Decision:**

#### XS-004: Face manoeuvre reads an up vector nothing ever writes

*port-differs; Common.dll, AI ideas*

Case 2 of the face manoeuvre's update reads three floats at +0x6c, +0x78 and +0x84 of the object as an "up" hint. No code in Common.dll was found that writes them. Retail's constructor leaves that region as allocated, so retail computes with whatever the heap block held; the port's constructor zeroes the whole unnamed region +0x65..+0x8b, so the port computes with a zero vector.

- **Effect:** If case 2 is reached, retail's ship rolls towards an arbitrary direction that can differ from run to run, while the port's result is always the same. Whether the stock game reaches case 2 is not established.
- **Reached by:** unknown: needs the writer of the idea's mode value to be traced.
- **A fix would be:** Nothing to fix towards retail short of not zeroing the region (which would bring back the run-to-run variation). Record as a deviation of the "uninitialised memory read as zero" family, which the owner decided on 2026-10-08.
- **Where:** src/Common/AI/Ideas/common_faceidea.cpp:40 `FaceIdea::FaceIdea` (`Opaque65{}`); `FaceIdea::Update` case 2; retail FUN_062d6750 (constructor)
- **Basis:** confidence medium: read the port constructor and the note above Update; the statement that retail leaves the bytes alone is from the phase 10 log, not re-read. Recorded so far: in a source comment: partly (the "no writer found" note above Update); in deviations.md: no. From: phase10/common "Left as byte offsets".
- **Decision:**

#### XS-007: Wait-for-ship directive constructor writes a field retail leaves alone

*port-differs; Common.dll, AI directives*

The port's default constructor zeroes the member at +0x10 (`Field_10`). Retail's constructor does not write that member. Nothing in Common.dll reads it.

- **Effect:** None found: the member has no reader. The port's object starts with a defined value where retail's has whatever the memory held.
- **Reached by:** never: the member is not read.
- **A fix would be:** Drop the initialiser to match retail, or record the zeroing as a deliberate deviation.
- **Where:** src/Common/AI/common_directiveops.cpp:409 `DirectiveWaitForShip::DirectiveWaitForShip`; retail default constructor at 062db250
- **Basis:** confidence medium: reported by the phase 14 naming agent from the retail constructor; not re-read by the orchestrator. Recorded so far: in a source comment: no; in deviations.md: no. From: phase14/ai Noticed.
- **Decision:**

### Part 3: Content.dll

#### GA-019: Random mission tree path pick returns nothing for zero weight

*port-differs; content.dll, random mission generator*

When the weights of all tree paths add up to 0, retail returns the dword at the end of the weighted vector (heap garbage) and the caller dereferences it. The port deliberately returns null instead, which then faults in `ChooseTreePath` (line 1570ff).

- **Effect:** Both crash for a vignette tree whose weights sum to 0; the port's crash is a clean null access, retail's is a wild pointer.
- **Reached by:** modded or bad data: path weights come from FirstChildChance values in the vignette data.
- **A fix would be:** Make ChooseTreePath test for null and fail the offer.
- **Where:** src/Content/RandomMissions/RandomMissionGen.cpp:1552 `FRandomMissionGenerator::PickTreePath`; retail 06f9d070 (06f9d28b)
- **Basis:** confidence high: phase 2 read 06f9d070 including the end return; port read now. Recorded so far: in a source comment: yes (comment "Deviation:"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 15_Content.
- **Decision:**

#### GA-020: Bonus loot with no candidates is dereferenced

*port-differs; content.dll, random mission loot*

With no candidate record for the faction and difficulty, retail returns 0 and `BuildRmShipGroup` reads the archetype through it. In the port the same happens. In addition, when candidates exist but their weights sum to 0, retail dereferences the end iterator while the port returns null; both then crash in the caller.

- **Effect:** Generating a random mission for a faction and difficulty without a bonus loot entry crashes.
- **Reached by:** modded or bad data: shipped rmlootinfo.ini has two `faction = all` records with difficulty_range 0..100, so every difficulty has candidates.
- **A fix would be:** Test the result in BuildRmShipGroup and skip the bonus loot.
- **Where:** src/Content/RandomMissions/RandomMissionLoot.cpp:202 `PickRmBonusLoot` (zero-sum guard); src/Content/RandomMissions/RandomMissionGen.cpp:2031 `BuildRmShipGroup` (`Bonus->Archetype`); retail 06f564d0
- **Basis:** confidence high: phase 2 checked the rmlootinfo.ini coverage and the retail return; port read now. Recorded so far: in a source comment: yes (comment); in deviations.md: no. From: phase2/RETAIL_QUIRKS 15_Content.
- **Decision:**

### Part 3: Server.dll

#### GA-029: Login with an out-of-range session id is rejected, retail reads past the array

*port-differs; server.dll, login*

Outside single player, retail reads the slot's client id at `Players + session * 0x418 - 0xd0` with no range test and skips the login if it is non-zero. The port looks the slot up with a checked accessor and treats a missing slot as "no duplicate", then logs in.

- **Effect:** For a session id beyond the player array retail reads memory past it and decides on garbage; the port proceeds to PlayerDB::login.
- **Reached by:** network input: only a session id that DirectPlay never hands out; unreachable in stock play.
- **Where:** src/Server/server_iserverimpl.cpp:210-216 `IServerImpl::Login` (`player && player->client_id != 0`); retail IServerImpl::Login 06d450b0 (06d450ce)
- **Basis:** confidence high: decompile of 06d450b0 read now (`*(int *)(param_2 * 0x418 + -0xd0 + _Players) == 0`). Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/RETAIL_QUIRKS 20_Server.
- **Decision:**

#### GA-032: Centre of mass and target getters return codes retail crashes on

*port-differs; server.dll, pub::SpaceObj exports*

Retail narrows the object by a class mask and then calls through the result even when the mask test produced null. The port returns an error code instead.

- **Effect:** Retail crashes on a non-ship passed to GetTarget (and a null CObject passed to GetCenterOfMass); the port returns -1 / -2.
- **Reached by:** unknown: needs a script or plugin calling these on a non-ship object.
- **Where:** src/Server/Space/server_pubspace.cpp:517-519 `pub::SpaceObj::GetCenterOfMass` (returns -2 on a null CObject); :548-551 `pub::SpaceObj::GetTarget` (returns -1 for a non-ship); retail GetCenterOfMass (0x19040 in the source comment) and GetTarget 06cf9120 (`MOV EAX,[ECX+0x220]` on null, per the source comment)
- **Basis:** confidence high: phase 2 and later logs read; port read now. Recorded so far: in a source comment: yes (comments "Deviation:"); in deviations.md: no. From: phase2/RETAIL_QUIRKS 21_Server; phase2/LEFT_OPEN 21_Server.
- **Decision:**

### Part 3: RP9.dll

#### XS-002: Vertex conversion reads more texture sets than a descriptor holds

*port-differs; RP9.dll (retail rp8.dll), vertex buffer manager*

A vertex source descriptor has room for two texture-coordinate sets (+0x40 and +0x54; the source format follows at +0x68). The generic conversion loops over as many sets as the source format's count field says. Retail stores what it reads into two-element stack arrays with no bound, so a third set overwrites its own locals, including the loop counter. The port bounds the loop at eight and uses eight-element arrays, so it does not damage its stack but still reads sets 2 to 7 from memory behind the descriptor's two.

- **Effect:** With a mesh whose source format declares three or more texture sets, retail corrupts its stack (most likely a crash); the port reads the format word and whatever follows the descriptor as stream pointers and most likely crashes on the bad pointer instead. With one or two sets, which is all the stock data uses on this path, both behave the same.
- **Reached by:** modded or bad data: a model with more than two texture-coordinate sets that reaches the generic ("SLOOOW") conversion.
- **A fix would be:** Either bound the loop at two (the descriptor's real capacity; safe, differs from retail only where retail crashes) or reproduce retail's two-element arrays exactly. Record the choice in deviations.md.
- **Where:** src/RP9/RP9.cpp:5576 and :5576 (the two generic FVF conversions); src/include/render/IRenderPipeline.h:247 `FRpVertexSrcDesc::Tex`; retail FUN_06d21450 and its non-indexed sibling
- **Basis:** confidence high: read the port loop and retail FUN_06d21450 (two-element locals `aiStack_8c`, `aiStack_48`, `auStack_38`; loop bound `(SrcFvf & 0xf00) >> 8`) Recorded so far: in a source comment: partly ("Generic conversions retain the unchecked byte walk for texture channels"); in deviations.md: no. From: phase10/engine "Left as byte offsets".
- **Decision:**

### Part 3: EngBase.dll

#### EN-044: Port returns defined values where retail leaves the return register unset

*port-differs; EngBase, Deformable2, RendComp, SoundManager, base channel and component tables*

Retail's empty virtual slots are bare `ret n` and the return register keeps whatever the caller left in it; the port gives those slots a fixed return value (0 or GR_GENERIC). Callers that read the result see a defined value instead of an undefined one.

- **Effect:** A caller that tests the result of these slots takes the port's branch (failure with GR_GENERIC for the hardpoint component slots), retail's takes a branch depending on a stale register; the behaviour in retail is not predictable.
- **Reached by:** stock game: any call to those slots; whether anything reads the result was not traced.
- **Where:** src/EngBase/EngBase.cpp:106 `StubRet8` / `StubRetC` (return GR_GENERIC; retail 06612160, 06626ce0), 488 `FTypedChannel::Apply` and neighbours (return 0; retail slots LAB_0661b820, 0661b810, 06612160, 0661ad30 in table 066294ac), src/EngBase/EngBaseEngine.cpp:1348 `EngineAddRefHandle` (0 for an invalid handle; retail LAB_066213b0); similar sites: src/Deformable2/Deformable.cpp:345, src/RendComp/TriMeshPlugin.cpp:701 and 2334, src/SoundManager/SoundManager.cpp:788, 1125, 1614, 1731
- **Basis:** confidence medium: retail slot bodies read in phase 2; the list of other sites comes from grepping the comments. Recorded so far: in a source comment: partly (comments at the sites); in deviations.md: no. From: phase2/RETAIL_QUIRKS 27_engine (base FTypedChannel table, hardpoint table); phase2/LEFT_OPEN 27_engine (slots 41/43).
- **Decision:**

#### EN-046: Joint-to-local call differs from retail in argument, result and bad type

*port-differs; EngBase, instance joints*

Retail takes an extra stack argument which it passes to the joint functions, returns garbage in the upper register bits for the "nothing to do" cases, and indexes a seven-entry function table with the joint type unchecked. The port drops the argument, returns 0, and returns 0 for a type outside the seven known ones.

- **Effect:** An unknown joint type would call a wild pointer in retail and returns 0 in the port.
- **Reached by:** modded or bad data.
- **Where:** src/EngBase/EngBaseEngine.cpp:2441 `ApplyJointToLocal`; retail FUN_06625560
- **Basis:** confidence medium: decompiled FUN_06625560 read; table length inferred from the port's seven cases. Recorded so far: in a source comment: no; in deviations.md: no. From: phase7/engine Suspected issues (ApplyJointToLocal).
- **Decision:**

### Part 3: alchemy.dll

#### EN-017: Port keeps an attach table retail does not have

*port-differs; alchemy, node attach bookkeeping*

The port records every attach in a growing array of (parent, child) pairs that nothing reads for any purpose; retail's attach only links the node tree and AddRefs.

- **Effect:** An allocation failure while growing the array makes the port return out-of-memory from the attach after the node was already linked, which retail never does; otherwise only extra memory.
- **Reached by:** never in practice.
- **A fix would be:** remove the table (changes FAlchemy's layout).
- **Where:** src/alchemy/alchemy_alchemy.cpp:488 `FAlchemy::AttachNode` (`Attaches_`), 543 `DetachNode`, 849 `ClearAttaches`; retail FUN_06201e90 has none
- **Basis:** confidence high: read FUN_06201e90 and the port. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/LEFT_OPEN 25_render (Attaches_).
- **Decision:**

#### EN-018: Field callbacks take a time-step argument retail lacks

*port-differs; alchemy, particle fields*

Both field virtual functions have a third parameter `Dt` in the port that retail's bodies do not take; every override ignores it and callers pass 0.0f. (Retail's FUN_062445c0 pushes `local_18` and `&param_2` only.)

- **Effect:** None inside the module; the vtable signature differs from retail's stack layout (stdcall callee pops 12 not 8), so only an outside caller using retail's convention could misbehave.
- **Reached by:** never.
- **A fix would be:** drop the parameter; changes many signatures.
- **Where:** src/alchemy/alchemy_types.h:881 `IGenericFx::BeginField` and 881 `ApplyFieldToVel`; retail FUN_062445c0 (calls slot +0xa4 with two arguments)
- **Basis:** confidence high: decompiled FUN_062445c0; all overrides read. Recorded so far: in a source comment: yes (header comment); in deviations.md: no. From: phase2/BEHAVIOUR_CHANGES 26_render (TestParticleSpawn).
- **Decision:**

### Part 3: Deformable2.dll

#### EN-013: Part destructor tests the LOD holder for null, retail does not

*port-differs; Deformable2, deformable part*

The port skips the first release of the LOD holder when it is null; retail calls it with no test. The second release (when still set) is the same in both.

- **Effect:** A part that was constructed but never bound to a holder is destroyed cleanly in the port; retail would fault.
- **Reached by:** modded or bad data: a failed part load that leaves the holder null and then destroys the part.
- **A fix would be:** remove the test to match retail, or keep (safer).
- **Where:** src/Deformable2/DeformablePart.cpp:46 `FDeformPart::Reset`; retail FUN_065f6760 (first FUN_065f17e0 call)
- **Basis:** confidence medium: the phase 7 log states retail has no test; not re-read in retail here. Recorded so far: in a source comment: no; in deviations.md: no. From: phase7/engine Suspected issues (FDeformPart::Reset).
- **Decision:**

### Part 3: Thorn.dll

#### EN-056: Spline paths with zero or one point behave differently from retail

*port-differs; Thorn, spline paths*

Retail faults on a count of 0 (store through the null time vector) and reads an uninitialised stack fill for a count of 1; the port leaves an empty core for 0 and a zero-filled one for 1.

- **Effect:** A path with zero points is accepted without a fault in the port.
- **Reached by:** modded or bad data.
- **Where:** src/Thorn/SplinePath.cpp:1427 `LoadPointsInternal`; retail FUN_06f21ca0, FUN_06f22630
- **Basis:** confidence high: phase 2 read both retail functions. Recorded so far: in a source comment: yes (Deviation comment at 1415); in deviations.md: no. From: phase2/LEFT_OPEN 27_engine (SplinePath LoadPointsInternal).
- **Decision:**

#### EN-057: Thorn script string assignment ignores allocation failure

*port-differs; Thorn, event connect strings*

Retail uses a VC6 basic_string whose allocation failure behaviour is not reproduced.

- **Effect:** Visible only on allocation failure.
- **Reached by:** never.
- **Where:** src/Thorn/ThornScene.cpp `FThornConnectString::Assign`
- **Basis:** confidence low: not read again here; log statement only. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/LEFT_OPEN 28_engine (FThornConnectString::Assign).
- **Decision:**

## 4. Safety checks the port had and lost

Checks an earlier version of the port had that retail lacks; the sweeps removed them to match retail, so the port is as fragile as retail in these places. Decision per entry: leave removed, or put back and record as a deviation.

### Part 4: freelancer.exe

#### CA-009: LOD section reader no longer tolerates a null reader

*guard-removed; freelancer.exe, client archetype companions (`[LOD]` section)*

The port used to return early when the INI reader pointer was null; the sweep removed the test because retail calls `read_value` on the reader at once.

- **Effect:** A null reader would crash at once; the INI loader never passes null, so nothing changes in play.
- **Reached by:** never: the loader always passes a reader.
- **Where:** src/freelancer/Client/Common/client_cliobj.cpp:1415 `FCliObj::Lod`; retail FUN_00407030 / FUN_004023f0 (004023fc `mov ecx,edi; call [005C669Ch]`)
- **Basis:** confidence high: phase 2 note with retail instructions; current port forwards straight to `ApplyLodSection`, which calls `Reader->read_value()` first. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/BEHAVIOUR_CHANGES 01_freelancer (FCliObj::Lod).
- **Decision:**

#### CB-039: Old null tests of the port removed (guard-removed list)

*guard-removed; freelancer.exe, client space objects and effects*

Phase 7 removed `this == nullptr` tests that retail does not have. The effect base constructor, `Init`, `LensFlareFree` and `SpinesFree` now run without a test; the loaders only keep the path and nickname tests (see CB-033). `BakeCorona` (FUN_0050d930) and `ClearEquipFx` (FUN_00533080) were also listed, but both still carry null tests (CB-033, CB-040).

- **Effect:** None unless a caller passes a null object; the port is now as fragile as retail there.
- **Reached by:** never.
- **Where:** src/freelancer/Client/Space/Effects/effect_base.cpp:87 `FEffectBase::FEffectBase` (retail FUN_004f79f0); src/freelancer/Client/Space/Environment/star_sphere.cpp `FSunEffectBody::Init` (FUN_0050d300), `FStarFxChild40::LensFlareFree` (FUN_0050f340), `FStarFxChild40::SpinesFree` (FUN_0050fb50), and the `this == nullptr` part of the entry tests of the four loaders (FUN_0050c950, FUN_0050d420, FUN_0050f3a0, FUN_0050fba0)
- **Basis:** confidence high: read each function head; compared with the retail listing for BakeCorona. Recorded so far: in a source comment: no; in deviations.md: no. From: phase7/client-space Null tests dropped.
- **Decision:**

### Part 4: Server.dll

#### GA-037: Client-interface null tests were removed from server paths

*guard-removed; server.dll, PlayerDB, IServerImpl, pub::Player exports*

The port had tests of `g_pClientInterface` (and of the player array in `SetMOTD`) before calling through it; retail loads the interface and calls with no test. Phase 2 removed them, and a grep now finds only the two tests retail has (Shutdown at IServerImpl.cpp:151 and DumpPacketStats at server_iservers.cpp:1255). The ten tests in server_pub.cpp that the later log lists as unchecked are gone.

- **Effect:** Calling any of these before the client interface is loaded (or after Shutdown) now dereferences null as retail does.
- **Reached by:** never: the interface is set at startup and cleared only in Shutdown.
- **Where:** src/Server/server_playerdb.cpp:3371 `PlayerDB::logout`, :3500 `SendGroupID`, :3513 `SendSystemID`, :3478 `SetMOTD`, :2693 `DeleteAccount`; src/Server/server_iserverimpl.cpp:203-220 (`Update`, `Login`, `OnConnect`); src/Server/server_pubplayer.cpp (`pub::Player::MarkObj` at :78, `CfgInterfaceNotification`, `SetNumKills`, `PopUpDialog`, `SetRank`, `SendNNMessage`, `Audio::SetMusic` and others); retail 06d543c0, 06d54890, 06d54900, 06d546e0, 06d52040, 06d45140, 06d45101, 06d55620..06d5ef20
- **Basis:** confidence high: grep of src/Server for `g_pClientInterface` tests done now. Recorded so far: in a source comment: partly (comments "not null-tested"); in deviations.md: no. From: phase2/BEHAVIOUR_CHANGES 20_Server, 21_Server; phase2/LEFT_OPEN 20_Server.
- **Decision:**

#### GA-038: Null tests on star system and archetype were removed

*guard-removed; server.dll, star system player add, solar and good lookups*

Phase 2 removed a `SystemInfo != nullptr` test before SendSystemID and the null tests on the solar archetype and the loot's contents archetype, because retail reads through the pointers untested.

- **Effect:** A star system without a universe record, or a loot or solar without an archetype, now crashes where the port used to continue.
- **Reached by:** never in stock play; needs a corrupt universe or loot.
- **Where:** src/Server/Space/server_starsys.cpp:358 `StarSystem::add_player` (`SystemInfo->NicknameId`); src/Server/Space/server_pubspace.cpp:383 `pub::SpaceObj::GetSolarArchetypeID`; src/Server/server_pubmisc.cpp:419 `pub::GetGoodID`; retail 06d07ec1, 06cf8c30, 06cf99a0
- **Basis:** confidence medium: add_player line read now; the two archetype functions taken from phase 2. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/BEHAVIOUR_CHANGES 20_Server, 21_Server.
- **Decision:**

### Part 4: alchemy.dll

#### EN-016: Attach lost its null guards on purpose

*guard-removed; alchemy, node attach*

The port had returned early on a null child and tested the parent before AddRef; phase 2 removed both because retail calls through the child and the new parent without tests.

- **Effect:** Attaching a null child crashes; the attach parent AddRef is unconditional.
- **Reached by:** modded or bad data.
- **A fix would be:** restore the guard if safety is preferred.
- **Where:** src/alchemy/alchemy_alchemy.cpp:473 `FAlchemy::AttachNode`; retail FUN_06201e90
- **Basis:** confidence high: decompiled FUN_06201e90 has no tests. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/BEHAVIOUR_CHANGES 25_render (AttachNode).
- **Decision:**

### Part 4: Thorn.dll

#### EN-054: Thorn Attach no longer tolerates a null engine object

*guard-removed; Thorn, scene attach*

The port returned an error for a null engine object for some types only; phase 2 removed that guard because no retail type tolerates null.

- **Effect:** A null engine object crashes in the first interface query, as in retail.
- **Reached by:** modded or bad data.
- **A fix would be:** restore the guard if safety is preferred.
- **Where:** src/Thorn/ThornScene.cpp:766 `FThornScene::Attach`; retail LAB_06f392a0, FUN_06f41700, FUN_06f43730, LAB_06f43230
- **Basis:** confidence high: phase 2 read all four binders. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/BEHAVIOUR_CHANGES 28_engine (Attach).
- **Decision:**

### Part 4: SoundStreamer.dll

#### EN-041: Streamer factory and outer-bind null tests were removed

*guard-removed; SoundStreamer, factory*

The port returned errors on null Iid, Out, Instance, Desc, Desc->Name and InnerOut; phase 2 removed them because retail has none (the failure tail's InnerOut test is kept).

- **Effect:** Passing a null pointer to these now crashes as in retail.
- **Reached by:** modded or bad data.
- **A fix would be:** restore the tests if safety is preferred.
- **Where:** src/SoundStreamer/SoundStreamer.cpp:954 `FSoundStreamerFactory::QueryInterface`, 982 `CreateInstance`, 1043 `FSoundStreamer::BindOuter`; retail LAB_06ef3b80, LAB_06ef3bf0, 06EF3C7F..06EF3CCA
- **Basis:** confidence high: retail instructions quoted in phase 2. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/BEHAVIOUR_CHANGES 27_engine (three SoundStreamer items).
- **Decision:**

## 5. Suspicions that could not be settled

Observations that could not be confirmed or refuted against the retail code in this pass.

### Part 5: freelancer.exe

#### XS-009: Nebula lightning bolts look as if they never draw

*unverified; freelancer.exe, nebula lightning*

The `[Lightning]` loader sets the bolt timer negative. The draw function returns unless the timer is zero or more. The agent found nothing in retail that advances the timer, so the bolts (not the cloud flashes, which use another timer) would never be drawn.

- **Effect:** If true, the lightning bolt effect of nebulae is dead in retail and in the port alike. If an update exists that was not found, the port may lack it and the bolts would be missing only in the port.
- **Reached by:** unknown.
- **A fix would be:** Settle it by looking for a writer of +0x00 of the lightning record in retail outside the two functions, or by watching a nebula with lightning in the original game.
- **Where:** src/freelancer/Client/Space/Environment/nebula.h:222 `FNebulaLightning::Timer`; retail load FUN_00552570, draw FUN_005529b0
- **Basis:** confidence low: one agent's search for a writer; the Ghidra listing of freelancer.exe has gaps, so a missing writer is possible. Recorded so far: in a source comment: partly (the member comment says only the load writes it); in deviations.md: no. From: phase14/client-space Noticed.
- **Decision:**

### Part 5: Common.dll

#### XS-005: Three different numberings of an attachment's fate after destruction

*unverified; Common.dll and Server.dll, equipment, archetype groups and fuses*

One small integer says what happens to a part when it is destroyed, and three places number it differently. The enum `SubObjFate` names 1 Destroyed, 2 Separated, 3 HealthProxy, 4 Loot (names taken from the community SDK). The attached-equipment code uses 1 stay, 2 debris and treats 3 and 4 as known, warning "FATE_UNKNOWN, using FATE_DISAPPEAR" for anything else. The server's fuse parser stores debris as 2, disappear as 3 and loot as 5, and casts them to the enum, so a fuse "disappear" carries the name HealthProxy and "loot" has no enumerator; `destroy_cargo` and `CArchGroup::Destroy` accept 4 and 5 alike. Retail's own name table for the value returns "???" for every entry, so no retail text settles which numbering is the real one.

- **Effect:** The code compares the right numbers everywhere that was read, so nothing is known to misbehave. One path was not traced: whether a fuse with `fate = loot` (5) can reach `CAttachedEquip::Disconnect`, which would then print the FATE_UNKNOWN warning and detach the part in place.
- **Reached by:** unknown: needs the path from a fuse action with `fate = loot` on a hardpoint attachment to `CAttachedEquip::SetFate` to be traced.
- **A fix would be:** Decide which numbering is the id space (the fuse keyword values 2 / 3 / 5 are the only ones backed by retail text), rename the enum to it and use the enumerators at all sites; no change to compiled code is expected.
- **Where:** src/include/common_misc.h:294 `DamageEntry::SubObjFate`; src/Common/Equipment/common_cattachedequip.cpp:45 `CAttachedEquip::Disconnect`; src/Common/Objects/common_carchgroup.cpp:178 `CArchGroup::Destroy`; src/Server/server_fuse.cpp:370 (the fuse `fate` key); src/Server/Space/server_eqobj.cpp:1644 `EqObj::destroy_cargo`
- **Basis:** confidence low: the three code sites were read by three reviewers; retail's handling of the values 3 and 5 was not settled. Recorded so far: in a source comment: partly (common_carchgroup.cpp explains the extra values); in deviations.md: no. From: phase6/integrate; phase6/common-rest; phase6/server (merged from CB-046, CO-037, GA-034).
- **Decision:**

### Part 5: Content.dll

#### GA-025: Player ship-destroyed flag is written and never read

*unverified; content.dll, content player state*

The byte at +0x20 of the player state is set to 1 when the player's ship is destroyed and has no reader anywhere in the port. Whether retail reads it somewhere I did not look: the log only says "no reader in Content".

- **Effect:** Nothing visible in the port.
- **Reached by:** never in the port.
- **Where:** src/Content/Core/GameSupport.cpp:614 `bShipDestroyed = 1`; src/Content/Core/ContentPlayerState.h:178 `FContentPlayerState::bShipDestroyed`
- **Basis:** confidence low: grep of src/Content only; I did not scan content.dll.asm for readers of that offset. Recorded so far: in a source comment: yes (comment "No reader in Content"); in deviations.md: no. From: phase2/LEFT_OPEN 13_Content.
- **Decision:**

### Part 5: flmaterials.dll

#### EN-036: Shadow material layer count starts as the context pointer

*unverified; flmaterials, shadow material*

The layer count is initialised with the numeric value of the context pointer and then filled by GetPassCount of the replaced material; if the material does not write it, the shadow layer count is a pointer value.

- **Effect:** Unknown; with a count above one the shadow bind takes the multi-layer path.
- **Reached by:** unknown: depends on whether every replaced material's GetPassCount writes its out value.
- **Where:** src/flmaterials/MaterialImpl.cpp:3990 `FShadowMaterial::Bind`; retail LAB_066fa3f0 (not disassembled)
- **Basis:** confidence low: the retail body is not in the export; looked at the port and the phase 9 note. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/LEFT_OPEN 26_render (BindShadow); phase9/materials Suspected issues.
- **Decision:**

### Part 5: Thorn.dll

#### EN-058: Thorn event start and stop have a second, probably unreachable type chain

*unverified; Thorn, events*

The early dispatch tests the constructed type; the trailing chain tests the descriptor type again for the same types (IK, particle system, reverb ...). Whether the second chain is reachable depends on events whose descriptor type differs from their constructed type.

- **Effect:** Unknown.
- **Reached by:** unknown.
- **Where:** src/Thorn/ThornEvent.cpp:3538 `FThornEvent::Start` (trailing chain after the early dispatch), `Stop`, `StillRunning`
- **Basis:** confidence low: read the port's first 75 lines of `Start`; did not trace the type changes. Recorded so far: in a source comment: no; in deviations.md: no. From: phase2/LEFT_OPEN 28_engine (FThornEvent::Start / Stop / StillRunning).
- **Decision:**

### Part 5: SoundManager.dll

#### EN-047: Sound algorithm name "NONE" can never be chosen from flags

*unverified; SoundManager, device startup*

The flags value is masked with 0x3C0 and then compared with 0x400, which can never be equal; the name "NONE" is only reachable through the INI string comparison.

- **Effect:** The selected algorithm name is "USER" instead of "NONE" for a flags value of 0x400.
- **Reached by:** unknown.
- **Where:** src/SoundManager/SoundManager.cpp:2917 `StartupDevice`; `kSoundFlagAlgNone` in src/include/soundmanager.h:44
- **Basis:** confidence low: the retail function holding this compare is not decompiled in the export (searched `0x3c0` and `0x400` in soundmanager.dll.asm; only an unrelated `push 0x400`). Recorded so far: in a source comment: no; in deviations.md: no. From: phase6/ivp-engine Suspected issues (AlgBits).
- **Decision:**

## 6. Port differences that are already recorded

Listed for completeness and for the planned re-review of `deviations.md`; each entry names the section.

### Part 6: freelancer.exe

- **CA-006: Inherit with a shared LOD list does not free it, retail does.** The base `Inherit` copies all fields (so the recipient's LOD pointer equals the donor's) and then calls `CopyLodChain` with the destination slot and the source being the same chain. Retail frees that chain and then reads the freed nodes; the port skips the free when destination and source are the same chain. *Effect:* Retail reads freed memory and leaves the donor with a dangling LOD pointer; the port leaves the donor's list intact. In both the recipient ends with an empty list. Where: src/freelancer/Client/Common/client_cliobj.cpp:855-856 `CopyLodChain`; retail FUN_00402500 (0x00402510..0x00402520 frees, 0x00402550 / 0x00402565 read)

### Part 6: Server.dll

- **GA-033: Character save writes zeros where retail writes stack garbage.** Retail copies nine uninitialised stack dwords of orientation into the record when no `rotate` was found, hands an uninitialised pointer to WideToHex when the reputation lookup misses, and reads the file magic into an uninitialised dword. The port writes zeros, passes null (which faults the same way) and zeroes the magic. *Effect:* Orientation is garbage in retail and zero in the port; a reputation miss faults in both. Where: src/Server/server_playerdb.cpp:1488-1490 `PlayerData::serialize_to_file` (orientation copy); :1424-1428 (Vibe::Get miss, passes nullptr to WideToHex); :3194 (template magic read); retail FUN_06d4ccd0

## 7. Retail bugs out of reach of the stock game

Reproduced retail bugs that need modified or damaged data, or that no path reaches. Proposed as one decision: keep all; pull out any entry you want fixed.

### Part 7: freelancer.exe

- **CA-001: Character animation queue writes before the body when five are queued.** A body has four animation slots (a name string and a playback id each). The code looks for the first slot whose id is -1; when all four are in use the slot index stays -1, and the animation name is copied to `AnimNames[-1]`, 0x84 bytes before the first name, and the playback id is written to `AnimIds[-1]`, the last dword of the fourth name. Retail does the same, and the port reproduces it (including the identical copy inside the comm window code). *Effect:* The name (up to 0x7f characters) is written starting 0x3c bytes in front of the body object, over the heap header and the tail of the preceding heap block, so a later free or allocation can crash. The id written to `AnimIds[-1]` corrupts the fourth animation's name tail. *Fix:* Stop queueing when no slot is free (return false before the copy). Where: src/freelancer/Client/Common/Graphics/engine_character.cpp:488 `FEngineCharacterBody::PlayAnimation`; src/freelancer/Client/Space/HUD/hud_comm.cpp:1072 and :1121 (the copy HUD_Receiver inlines); retail FUN_00560ab0 (00560b11 `or edx,-1`, 00560b36 `imul edx,edx,0x84`)

- **CA-002: Fifth costume accessory is built into the first animation name.** The accessory loop is bounded with "index above 4" instead of "index at or above 4", so index 4 is processed although the body has only four mesh holders (`Accessories[0..3]`). The holder pointer for index 4 points at the memory right behind the array, which is the first animation name string. *Effect:* The engine instance of the fifth accessory and its first material path are stored over the first animation name's length field and first bytes. The body keeps working, but the saved animation name is garbage until the next animation replaces it. *Fix:* Break when the index reaches 4 (`>= 4`). Where: src/freelancer/Client/Common/Graphics/engine_character.cpp:572 `FEngineCharacterCache::FindOrCreate` and :432 `FEngineCharacterBody::Build`; retail FUN_004c9a80 004c9c34 `cmp dword ptr [esp+10h],4; ja 004C9D44`

- **CA-004: Point light creation uses a null light when allocation fails.** When the block pool returns null the constructor is skipped, and the type, position, colour and range setters and the virtual `Enable` are then called on a null light. Separately, the warning printed when the light cannot be enabled passes the float range as a double to a `%d` field. *Effect:* Out of memory crashes the client at address 0. When a light cannot be enabled, the log line prints garbage instead of the range and the next argument is shifted. *Fix:* Return null when the pool block is null; pass `(int)Range` (or use `%f`) in the warning. Where: src/freelancer/Client/Common/Graphics/engine_light.cpp:1273-1293 `GameLightCreatePoint`; retail FUN_00537af0

- **CA-012: Room with 64 characters overwrites the scene flags with a pointer.** A new room character is stored into the first empty one of 64 slots. When none is empty the slot index stays -1 and the pointer is stored at offset +0x514, the four scene flags directly in front of the array; the port copies the pointer bytes into `SceneFlags` explicitly. The character object is then not owned by any slot. *Effect:* The four scene flags (which include the "start script ran" flag) are overwritten with the bytes of the pointer and the character is never updated or deleted. *Fix:* Delete the new character and return when no slot is free. Where: src/freelancer/Client/GameFlow/room_control.cpp:1103 `FRoomRuntime::UpdateCharacter`; retail FUN_00449e60 (`mov [ebp+esi*4+518h],eax`, esi = -1)

- **CA-013: Room start script search assumes behaviour and character exist.** For every character record of the room the code looks up the script behaviour with the same id and tests its autoplay flag, with no check that the lookup found one. After a start script was found, the character object with that key is looked up in the 64 live slots and its placement is read, again with no check. *Effect:* A character that names a behaviour the room does not define crashes the client with a read near address 0 when the room loads. A start-script character that has no live object (for example one without a costume, which `UpdateCharacter` skips) crashes the same way. *Fix:* Skip characters whose behaviour is not found; do not run the start script when the live character is missing. Where: src/freelancer/Client/GameFlow/room_control.cpp:1186 `FRoomRuntime::FindStartScript` (`Behavior->bAutoplay`) and :1211 `RoomControlRunStartScript` (`Character->Placement`); retail FUN_00449f40 (`cmp byte ptr [edx+9],1`), FUN_0044aca0 at 0044acec and LAB_0044ab70 at 0044abc8 (`mov eax,[edi+1B8h]`)

- **CA-014: Collision damage reads a collision group that may not exist.** The first loop forces a null mesh name to "" and then tests the name for null again, which cannot be true. For every destroyed collision group it also skips a missing group. The second loop (attaching the damage meshes) uses the same group lookup with no test and dereferences the result. *Effect:* If the player's saved collision group list holds a group id the ship archetype does not define, the second loop reads through a null pointer and the client crashes when the damage is applied. (The redundant name test does nothing.) *Fix:* Skip a group when `get_group_by_id` returns null in the second loop. Where: src/freelancer/Client/GameFlow/gf_object_ship.cpp:911-912 `GfShipApplyCollisionDamage`; retail FUN_004482b0 (second loop `call [005c6220h]; mov eax,[eax+44h]`); also :891-895 (redundant null test)

- **CA-017: Missing saved table column value asks for a four gigabyte vector.** Both registry queries for "Columns" or "Rows" return size -1 when the value is missing or not binary. The only test is that both sizes are equal, so a missing value passes, and the vector is resized to 0xffffffff / 4 = 0x3fffffff floats. *Effect:* The resize cannot be satisfied (about 4 GB); with the port a `std::bad_alloc` is thrown and the game aborts; what retail's allocator and the fill loop do with the failure was not traced. The server select or character select page then fails to open. *Fix:* Treat size -1 as "not saved" and return. Where: src/freelancer/Client/Interface/UIPage/ui_fast_table.cpp:524 `LoadEdgeVector` (called from `FUiFastTableEdges::LoadFromRegistry` :532); retail FUN_0058c470 (0058c514 `cmp eax,esi; jnz`)

- **CA-018: Table tooltip lookup dereferences null for a cell without a tip.** When tooltips are enabled in column, row or cell mode, the tip record for the hovered index is taken from the table's tip list; an index outside the list gives null, and the next line reads a field of the record with no test. *Effect:* Moving the mouse over a row, column or cell that has no tip record crashes the client with a read at address 4. *Fix:* Test the record for null before reading it. Where: src/freelancer/Client/Interface/UIPage/ui_fast_table.cpp:1003-1007 `UiFastTable::Update`; retail FUN_0058e5a0 (0058e8fc `cmp [ecx+4],ebx`)

- **CA-019: Table layout reads a cell slot that does not exist.** The cell address is computed from row, column and the flat index and stays null when any is out of range; the next statement tests the cell pointer through that address with no check. *Effect:* A table whose cell list is shorter than rows times columns crashes the client with a read at address 0 during layout. *Fix:* Skip when the cell address is null. Where: src/freelancer/Client/Interface/UIPage/ui_table.cpp:212 `UiTable::Layout`; retail FUN_00598210 (0059837b `xor esi,esi`, 0059837d `cmp [esi],0`)

- **CA-024: Sorted window draw list overruns its array past 1024 entries.** The draw list is a stack array of 0x400 pointers. Appending an entry with the highest layer checks the bound, but inserting in the middle (`memmove`) does not. *Effect:* With more than 0x400 visible layered windows the insertion writes past the array on the stack and crashes or corrupts it. *Fix:* Apply the bound on both paths. Where: src/freelancer/Client/Interface/win3d.cpp:209 `InsertSorted`; retail FUN_0059e5c0 (0059e656 `cmp edx,400h` on the append path only)

- **CA-027: Broken trade lane ring chain hangs the nav map build.** For each lane chain the code looks for the ring named by the previous ring's `next_ring`. When no unused ring has that name, the scan restarts from the first ring and repeats with no bound. *Effect:* The client hangs (endless loop) when the nav map of such a system is built. *Fix:* Break out of the chain when no ring is found. Where: src/freelancer/Client/NeuroNet/NavMap/nn_navmap_build.cpp:203-217 `NeuroNetNavMap::BuildLaneSegments`; retail FUN_004981f0 (004982c1 `JL`, 004982c5 `JMP 00498290`)

- **CA-028: Dealer buy limit divides by a package price of zero.** The count of affordable packages is credits divided by the package price (unsigned), with no test of the price. *Effect:* A market good priced at 0 crashes the client with a divide error when the dealer window computes the buy limit. *Fix:* Treat a zero price as unlimited credits. Where: src/freelancer/Client/NeuroNet/Economy/nn_dealer.cpp:1725 `NnDealer::GetMaxBuyCount`; retail FUN_004837a0 (0048381a `XOR EDX,EDX; DIV EDI`)

- **CA-039: Nav map debug teleport mode can never be switched on.** Retail has a debug mode where a click on the system map teleports the player ship ("TELEPORT TO?" text) controlled by the byte +0x818. The only store to that byte in the exe is the constructor's zero, so the mode is never on and the whole teleport branch cannot run. The port additionally stores 0 when the map is shown (nn_navmap.cpp:937), which has no counterpart in retail. *Effect:* None; the teleport beam code is unreachable and the debug text stays hidden. Where: src/freelancer/Client/NeuroNet/NavMap/nn_navmap_input.cpp:660-697 (release handler), nn_navmap.cpp:974, `bDebugTeleportMode`; also nn_navmap.cpp:937 (port store of 0 on show); retail NavMap constructor 0048e1c3 `MOV byte ptr [ESI+0x818],BL`

- **CB-004: Edit control dereferences its parent without a null test on typing.** Backspace and the character path call `Parent->AsWinControl()` without testing `Parent`. The Enter path tests it (line 1041). *Effect:* An edit control that has no parent window crashes on the first Backspace or typed character instead of ignoring it. *Fix:* Add the same `Parent == nullptr` early return as Enter; risk: none. Where: src/freelancer/Client/NeuroNet/Controls/nn_text_control.cpp:1071 and :1126 `NnEditControl::KeyEvent`; retail LAB_0058b7a0 at 0x0058b9b7 and 0x0058bc5b

- **CB-006: Repair list assumes every damaged collision group exists on the ship.** For each collision group in the player's saved damage list with health other than 1.0 the ship archetype is asked for the group by id and the result (`Group->Type`, `Group->HitPts`) is used without a null test. *Effect:* A saved collision group id that the ship archetype does not have (for example after a game data change) crashes the client when the repair screen opens. *Fix:* Skip the entry when the lookup returns null; risk: none. Where: src/freelancer/Client/NeuroNet/Economy/nn_repair.cpp:462 `NnRepair::PopulateList`; retail FUN_004b39b0

- **CB-007: News ticker uses the commodity record without a null test.** For each commodity the base trades, the good is looked up by id (`GoodList::find_by_id`) and its name id is read immediately. *Effect:* A market entry whose good id is not in the goods list crashes the client when the news page builds its ticker. *Fix:* Skip entries with a null good; risk: none. Where: src/freelancer/Client/NeuroNet/Missions/nn_news.cpp:560 `NnNews::BuildTicker`; retail FUN_004a5890

- **CB-017: Jump ship effect error prints a hash as a string.** When the gate's `jump_tunnel` is not found, the error text "gate tunnel '%s' not found." is given the 32-bit hash id of the tunnel name, not a string. *Effect:* The error message formatter dereferences the hash as a pointer; it crashes or prints garbage, instead of logging the name. *Fix:* Pass the name string; risk: none. Where: src/freelancer/Client/Space/Effects/jump_effect.cpp:534 `FJumpShipEffect` constructor; retail FUN_00503440 0x0050378b..0x00503791

- **CB-018: Exhaust nozzle average divides by zero when no nozzle resolves.** The average position is multiplied by `1.0 / Count` with no zero test. When the engine has nozzles but none of their hardpoints resolve, Count is 0 and the output becomes NaN (zero sum times infinity). *Effect:* The exhaust effect attachment point becomes NaN for that engine, so its exhaust and trail effects are placed at NaN. *Fix:* Return 0 for Count 0; risk: callers that expect a defined point must cope. Where: src/freelancer/Client/Space/Effects/client_equip_fx.cpp:1386 `CliEngineAvgNozzleLocalPos`; retail FUN_00528d70 0x00528f48

- **CB-021: Seeker, mine and countermeasure id buffers have no bound.** Equipment ids are collected into a fixed stack array of 26 (seekers) or 24 (mines, countermeasures) 16-bit ids with no bound check on the count. *Effect:* A ship with more matching launchers than the array corrupts the stack of the key handler. *Fix:* Stop collecting at the array size; risk: none. Where: src/freelancer/Client/Space/HUD/hud_status.cpp:1449 `HUD_Status::FireSeekerGuns` (`Ids[26]`) and :1957 (`Ids[24]`, USER_LAUNCH_MINES / USER_LAUNCH_COUNTERMEASURES); retail FUN_004dd4e0, 0x004dbcfe, 0x004dbda0

- **CB-022: Weapon group id lookup only bounds the output on a mismatch.** A matching launcher is stored into the output array without checking `Found` against the size (0x10 at both callers); the size is tested only when a name does not match. *Effect:* A ship with more than 16 launchers in one weapon group overruns the caller's 16-entry id array. *Fix:* Test `Found >= MaxIds` before the store; risk: none. Where: src/freelancer/Client/Space/HUD/hud_weapon_groups.cpp:189 `FWeaponGroups::GetGroupEquipIds`; retail FUN_004f5790 (store 0x004f58e8, test 0x004f58c8)

- **CB-023: Maneuver panel reads four maneuvers without checking the list size.** The creator builds four buttons from the first four entries of the maneuver vector with a fixed loop and no size check. *Effect:* With fewer than four maneuvers defined the buttons read past the vector. *Fix:* Bound the loop by the vector size; risk: none. Where: src/freelancer/Client/Space/HUD/hud_maneuvers.cpp:270 `HUD_Maneuvers::Create`; retail FUN_004d7b50

- **CB-026: Unknown solar or asteroid archetype in system file is used as a name string.** When the lookup of a solar or asteroid archetype by nickname fails (or the kind is unknown) after an error is logged, the register that held the name pointer is still the "archetype", and the code calls the material preload and `AddRef` on it, reading the bytes of the name string as an archetype object. *Effect:* Crash or memory corruption (AddRef writes into the string) when a system loads. *Fix:* Skip the entry after the error; risk: none. Where: src/freelancer/Client/Space/Environment/star_sys.cpp:185 `PreloadObjectArchetype`; retail FUN_00553100 (0x005531ef)

- **CB-029: Hazard warning update assumes the player object is a ship.** The per-frame update narrows the player's object to a simple (class bits 3) and then to a ship (0x503) and uses both results without null tests (`get_relative_health`, the scanner lookup in the equipment manager, `is_using_tradelane`). *Effect:* Crash if the player's object is not a ship while the update runs. *Fix:* Return when the ship is null; risk: none. Where: src/freelancer/Client/Space/HUD/hud_targetable_objects.cpp:4016, :4035, :4073 `FHudHazardWarning::Update`; retail FUN_004f4f50

- **CB-032: Scanner sweep loop never ends if its timer becomes NaN.** The sweep advances to the next hardpoint while `!(SweepTime < kSweepStep)`; a NaN time takes the loop body forever because the subtraction keeps it NaN. *Effect:* The client hangs in the scanner screen. Where: src/freelancer/Client/Space/HUD/hud_target.cpp:2223 `HudTarget::DrawScanSweep`; retail FUN_004e50d0 (0x004e5146 `FCOMP`, 0x004e5157 `JNP`)

### Part 7: Common.dll

- **CO-003: Countermeasure watcher can write past its eight-slot id array.** The watcher keeps `Ids`, an array of eight 16-bit equipment ids, but asks `find_equipment` for up to 0x40 countermeasure droppers and does not check the count it gets back. With more than eight droppers the ids run on into the next member of the system manager, the formation-leader state that follows the watcher. *Effect:* A ship with nine or more countermeasure droppers overwrites the start of the formation-leader block of its AI system manager with equipment ids, which corrupts the AI's formation state. *Fix:* Pass 8 as the capacity to `find_equipment`; risk: a ship with more than eight droppers would use only eight. Where: src/Common/AI/common_aifirecontrol.cpp:1037 `FCmDropperWatcher::Bind`; retail FUN_062eba70 region (Bind of the dropper watcher)

- **CO-006: Behaviour weighted pick can read stale or out-of-range scores.** When no candidate behaviour scores exactly 1.0, the manager builds prefix sums over the scores and walks the table of 21 entries (not the number of scores actually stored) until a prefix sum exceeds the random draw. If the draw is not below the last stored prefix sum (all weights tiny, so the 1e-5 offset in the draw dominates), the walk continues into scores left from earlier ticks and can run off the end to the dword at +0xBC. A chosen behaviour index of -1 hits an INT3 and then still calls `SetCurrentBehavior(-1)`. *Effect:* With very small transition weights the AI may switch to a stale behaviour or to an invalid index; with an invalid index the debugger breaks or the process crashes on the dispatch-table access. *Fix:* Bound the walk by `ScoreCount` and fall back to the last entry; risk: changes which behaviour is picked in the degenerate case. Where: src/Common/AI/common_behaviormanager.cpp:1487 `IBehaviorManager::UpdateBehaviorTick`; .cpp:1495 (INT3); retail .text:062d32f4..062d32fd

- **CO-012: Attack preference class index is not range checked.** The class id of each attack preference is used directly as an index into a fixed table of type masks. A personality that names a class id beyond the table reads whatever data follows the table. *Effect:* A bad personality entry gives a garbage target mask, so the AI attacks nothing or the wrong things; it only faults if the index is very large. *Fix:* Reject ids at or above the table size; risk: none for valid data. Where: src/Common/AI/common_targetmanager.cpp:529 `TargetManager::SelectAttackCandidate`; retail FUN_062ee600

- **CO-017: Loadout cargo line with mismatching fields hangs the loader.** When a combinable internal cargo line names an item already in the loadout, the code finds the first element with the same archetype and merges the counts. If that element's mission flag, owner or hardpoint differs, retail jumps back to the scan start instead of moving on, and the scan finds the same element again, forever. *Effect:* Loading a loadout file with two combinable cargo lines for one item that differ in mission flag, owner or hardpoint hangs the game or server at start. *Fix:* Skip to the next element with the same archetype or append when the fields differ; risk: none for valid data. Where: src/Common/Archetypes/common_loadout.cpp:57 `AddEquipmentItem` (loop restart); caller :213; retail 0630a0b0 (restart at 0630a0d0)

- **CO-018: Goods loader keeps a half-read good after a duplicate nickname.** After reading each `[Good]` block the loader pushes the new record into the list and keys it by id and archetype without testing whether reading stopped early (for example on a duplicate nickname). A block cut short is registered under the ids it had read so far, and a later good with the same key overwrites an earlier one. *Effect:* A duplicate or malformed good in the goods file yields a record with missing fields in the market data, or silently replaces the earlier good. *Fix:* Skip registration when the block read failed; risk: changes which good wins on duplicates. Where: src/Common/Archetypes/common_goodinfo.cpp:538 `GoodInfoList::load`; retail 06270e50

- **CO-021: Shield intruder checker is destroyed wrongly and left dangling.** The inlined destructor of the intruder checker calls `DestroyPhantom(0)` only when the checker's phantom pointer is already null, then deletes the checker. A live phantom is therefore never destroyed, and the shield keeps its pointer to the deleted checker. *Effect:* A shield with a live checker phantom leaks the physics phantom, and a second destruction of the shield would delete the checker twice. *Fix:* Destroy the phantom when it is non-null and clear the pointer; risk: none (unreachable). Where: src/Common/Equipment/common_ceshield.cpp:223 `CEShield::Destroy`; :225; retail 0629c110

- **CO-025: Space costume loader overruns the accessory array and faults on unknown accessories.** Each value after the head and body names is looked up with `find_accessory` and its id stored into the costume's accessory array with no null test and no bound; the count is incremented in the costume itself, which sits directly after the eight ids. An unknown accessory name dereferences null; a ninth accessory overwrites the count. *Effect:* A solar archetype with an unknown accessory name crashes the loader; one with more than eight accessories corrupts its costume record. *Fix:* Skip unknown accessories and stop at eight; risk: none for valid data. Where: src/Common/Objects/common_csolar.cpp:785 `ReadObj` (`space_costume` key); retail 062b7ff0

- **CO-051: Pierce triangle pairing writes through null when no partner exists.** Each front triangle without a partner takes the front triangle with the smallest dot product below -1e-6 and the pair is linked both ways. When no triangle qualifies the partner is null and the reverse link writes through null. *Effect:* The collision-mesh builder crashes for a mesh without a suitable opposing triangle. *Fix:* Skip the reverse link for a null partner; risk: none. Where: src/IVP/ivp_compact_builder/ivp_object_polygon_tetra.cpp:1245 `IVP_Object_Polygon_Tetra::pair_pierce_triangles`; retail FUN_0637a240

### Part 7: Content.dll

- **GA-003: Scan conversation calls through a null line.** The constructor chooses a comm line per scan event type. For the default case (type 0x17 or anything outside 0x11..0x18) and for a scan response whose listener is a player ship, no line is created and `Line` stays null, but the tail still calls `Line->CanPlay()` without a test. The port keeps this on purpose. *Effect:* A scan event of one of those kinds would crash the server or single-player game with a null call. *Fix:* Test `Line != nullptr` before `CanPlay()`; no risk. Where: src/Content/Comms/Gcs.cpp:2061 `FGcsScanConversation::FGcsScanConversation` (`Line->CanPlay()` after the switch); retail FUN_06ee55f0, tail at 06ee5a61

- **GA-007: Zone relief_time is zeroed by a negative repop time.** After reading `relief_time` the code tests the zone's `RepopTime` (a different member) and sets the relief time to 0 when that is negative. The sensible test would be on the relief time just read. *Effect:* A zone with a negative repop_time silently gets no relief time, so combat-end waiting before respawn is skipped. A negative relief_time itself is kept. *Fix:* Test `ReliefTime < 0.0f`; changes only zones with negative values. Where: src/Content/Encounters/ZonePopulation.cpp:107 `relief_time` key; retail content.dll.c ~64806

- **GA-012: Story loader copies mission names with unbounded strcpy.** The `Mission` key value is copied with unbounded `strcpy` into the 0x20-byte `MissionName`, and the second value into the generic mission path of the create parameters. Retail uses inline byte loops with no bound. *Effect:* A save file or story data with a mission name of 32 characters or more overwrites the adjacent members of the story object or the parameter block. *Fix:* Use a bounded copy with termination. Where: src/Content/Missions/Story.cpp:364 and :369 `FStory::OnLoad`; retail FUN_06ea6900

- **GA-013: Content parsers copy values into fixed buffers without a bound.** A behaviour name longer than 31 characters is copied past `BehaviorName`. The comm actions read accessory names while values exist and store each result at `AccessoryIds[AccessoryCount++]`, where the array has 8 entries and the loop has no bound. *Effect:* A mission script with a long behaviour name or more than eight accessory arguments overwrites neighbouring members of the action (and its heap neighbours) while the script loads. *Fix:* Bound the copy and the accessory count. Where: src/Content/Missions/MissionObjList.cpp:1404 `FObjListWaitForPlayerManeuver::Parse` (`strcpy` into the 0x20-byte `BehaviorName`); src/Content/Missions/MissionAct.cpp:3050 `ActSendComm::Parse` and :3146 `ActEtherComm::Parse` (accessory loop into `AccessoryIds[8]` with no limit); retail FUN_06f27c80, LAB_06ec49f0 (06ec4b60..8f), LAB_06ec87c0 (06ec88e4..913)

- **GA-014: Mission save writes guide text as the fprintf format.** The ship's guide line (the stored `[MetaBehavior]` text) is passed directly as the format string of `fprintf`, and the pointer is cast to `FLineGuide` for any guide type. Any `%` in the text is interpreted as a conversion. *Effect:* A meta-behaviour line containing a percent sign makes the save read arguments that were not passed, garbling the saved text or crashing the save. *Fix:* `fprintf(File, "%s", ...)`. Where: src/Content/Missions/MissionSave.cpp:149 `SaveGuideOrDirectives`; retail the function containing "[MetaBehavior]"

- **GA-017: Players-in-system target kinds loop forever.** The player iterator advances only past a player without a ship. As soon as a mission player has a ship, the loop never ends and keeps pushing the same player id into the line's list. *Effect:* The game thread hangs (and memory grows) when a random mission comm line targets these kinds. *Fix:* Advance the iterator on both branches. Where: src/Content/RandomMissions/RandomMissionMachine.cpp:1165-1181 `FRmRuntimeMachine::ResolveLine` (kinds PLAYERS_IN_SYSTEM and PLAYERS_OUT_OF_SYSTEM); retail LAB_06f89e90 table entries 06f8a138 (kind 10) and 06f8a0d3 (kind 11) (increment at 06f8a191 / 06f8a129)

- **GA-021: Random mission objective build uses a null map for unknown kinds.** A first switch picks the target map for each objective key; the default case leaves the pointer null and the insert then uses it. Retail reads `[0+8]` the same way. *Effect:* An objective text name that is not in the table crashes the generator. *Fix:* Skip the objective in the default case. Where: src/Content/RandomMissions/RandomMissionGen.cpp:3064 `FRandomMissionGenerator::BuildObjectives` (`Map->Objectives.insert` with `Map` still null for the default case); retail 06f9dee0

### Part 7: rpclocal.dll

- **GA-046: Space script request decoder copies into a null buffer.** After the length bound check the decoder copies the script name with `rep movs` to the packet's name pointer, which the constructor sets to null and nothing allocates. *Effect:* Decoding such a packet with a non-zero name length writes to address 0 and crashes. *Fix:* Allocate the name buffer before the copy. Where: src/rpclocal/rpc_wire_ch2.cpp:1598-389 `FPacket_FLPACKET_SERVER_REQUESTSPACESCRIPT::Decode`; retail LAB_06d98850 (06d98911, 06d9891f), ctor FUN_06d9db10 (06d9db34)

- **GA-047: Comm packet decoder trusts a signed byte count and id count.** The accessory id count is read as a byte (0..255) and that many dwords are stored into a block of eight (`Wire.Body.Ids[8]`) with no bound. The buffer count is read as a signed byte, shifted left and passed to `operator new` without a sign test (0x80..0xff become a huge size, which returns null; only the loop is gated by the sign). *Effect:* A packet with more than eight ids overwrites the packet structure; a count of 0x80 or more allocates a null buffer, and the loop that follows is skipped. *Fix:* Bound both counts. Where: src/rpclocal/rpc_wire_ch2.cpp:726-735 and :742-754 `FPacket_FLPACKET_SERVER_SENDCOMM::Decode`; retail 06dad539..06dad554, LAB_06dad40d

### Part 7: RemoteClient.dll

- **GA-040: Server-side packet loop never advances past decoded packets.** The loop advances its cursor by 2 per round and reduces the remaining count by the decoded size, but never moves the cursor past the packet body. A message holding more than one packet is therefore decoded from the wrong bytes. Allocate or decode failure disconnects the client. *Effect:* A client message holding two or more packets would disconnect the client or execute wrong packets. *Fix:* Advance the cursor by the decoded size. Where: src/RemoteClient/RemoteClient_transport.cpp:299-326 `CRemoteClientProxy::OnReceive`; retail 06b392a0 (06b392ed, 06b3932d, 06b39340)

### Part 7: RemoteServer.dll

- **GA-042: Trade response packet sends and frees a raw pointer.** The encoder writes the size and then the dword value of the data pointer, not the bytes. The remote-server side decoder allocates a block of that size, then overwrites its pointer with the wire dword (leaking the block); the packet destructor later frees that foreign address. The remote-client decoder (server side) reads a byte count and that many bytes where the encoder wrote only four. *Effect:* A trade response from a client has a stream that does not match its length (the server decoder fails and disconnects the client when Size > 4), and an RS-side decode would free a pointer from another process. *Fix:* Encode the data bytes and decode them back. Where: src/RemoteCommon/remote_packet_codecs.cpp:117-156 `FRpcTradeResponsePacket::Encode` / `Decode`; src/rpclocal/rpc_wire_generic.cpp:947-962 `FPacket_FLPACKET_CLIENT_TRADERESPONSE::Decode`; retail RS 06be3660 / 06be3780 (06be37f8, 06be3822), RC 06b54510, rpclocal LAB_06da9110 / LAB_06d9a660 (06d9a6d3..06d9a702)

- **GA-045: Group feelings packet has no relation count on the wire.** The encoder writes the name length, the name and the relations, but no relation count; the decoder reads a 16-bit count after the name. The decoder therefore takes the first two bytes of the first relation's feeling as the count and then reads that many eight-byte relations. *Effect:* A receiver of this packet gets wrong or truncated relation lists, or fails with a short buffer. *Fix:* Write the count in the encoder. Where: src/RemoteCommon/remote_server_channel_codecs.cpp:2339-2394 `FRpcServerSetGroupFeelingsPacket::Encode` / `Decode` (count read at :2385); src/rpclocal/rpc_wire_ch2.cpp:1493-330; retail RC 06b43960 / 06b43b10, RS 06bdcfa0 / 06bdd150 (06bdd070, 06bdd22a), rpclocal LAB_06d91890 (06d91903..06d919de)

### Part 7: RendComp.dll

- **EN-005: Locking an unmapped mesh channel dereferences a null slot.** Unlock looks up the locked-copy slot and the destination index array through the channel id; for a channel id that is not one of the nine mapped ones (or an extra stream of a group without extra streams) both stay null and the function still dereferences them. Neither lock nor unlock tests that the cursor points at a group. *Effect:* Unlocking an unmapped channel in edit mode writes through a null pointer, and in any mode the final `delete[] *Slot` dereferences it. *Fix:* return -1 when the slot pointer is null. Where: src/RendComp/TriMeshArchetype.cpp:1754 `FTriMeshArch::UnlockChannel` (`*Slot`, `Dest[...]`), also `LockChannel` at 1707; retail FUN_06c26000, FUN_06c25e30

- **EN-008: When two plugins claim an LOD file the last wins and leaks the first.** For each LOD level the manager asks every registered plugin to claim the level file and does not stop at the first claim, so the last claiming plugin's handle replaces the earlier ones, whose handles are never destroyed. The single-LOD path (`WalkPlugins`) does stop at the first claimant. *Effect:* With overlapping plugins an LOD would be rendered by the later plugin and the earlier plugin's handle leaks. With the shipped plugins (triangle mesh, sphere, vmesh) the claims are disjoint, so nothing visible. *Fix:* break after the first claim. Where: src/RendComp/RenderManager.cpp:480 `FRenderManager::MultiLevel`; retail FUN_06c33c50 (loop 06C33F00..06C33F30)

### Part 7: Shading.dll

- **EN-031: Removing a sub-texture that fails to resolve loops forever.** The scan over a group's members calls ResolveTextureRecord and on failure `continue`s without advancing the index, so the same member is retried indefinitely. *Effect:* The caller hangs when a member id no longer resolves. *Fix:* advance the index on failure. Where: src/Shading/TextureLibrary.cpp:2154 `FTextureLibrary::RemoveSubTexture` (loop at 2150..2166); retail FUN_06ec2680 (06ec26f0)

- **EN-032: Removing a material by unknown CRC dereferences null.** The record's CRC slot is looked up; when the record is not in the map the slot is null, and the final reference-count test dereferences it regardless. In the group path the null also reaches line 623's test. *Effect:* Removing a record that is not registered crashes. *Fix:* test the slot. Where: src/Shading/MaterialLibrary.cpp:642 `FMaterialLibrary::RemoveMaterial`; retail 06ecd700 (06ecd7c7 `cmp dword ptr [esi],1`)

- **EN-033: Setting a sub-texture with no match stores it in itself.** When the texture id is found, the parent record is AddRef'd (not the new child). When it is not found, a new anonymous record is created and stored in its own child list, and the intended parent is left unchanged. *Effect:* Sub-texture assignment with an unknown id leaves the parent without the child and leaks a self-referencing record. *Fix:* store into Parent->Children. Where: src/Shading/TextureLibrary.cpp:2233 `FTextureLibrary::SetSubTexture`; retail 06ec29d0 (06ec2b2b, 06ec2bde)

- **EN-034: Pixel format match compares blue bits with red bits.** The match compares the requested blue bit count with the descriptor's red bit count. *Effect:* A format whose red and blue bit counts differ would never match its own descriptor. In the nine descriptors red and blue counts are always equal (the table at TextureLibrary.cpp:245 was read), so nothing changes with shipped data; the TGA grayscale request (8, 8, 0, 0, 0) matches no descriptor either way and falls back to format 0. *Fix:* compare Blue with the blue count. Where: src/Shading/TextureLibrary.cpp:343 `MatchSourcePixelFormat`; retail FUN_06ed0bc0 (06ed0c0c)

### Part 7: EngBase.dll

- **EN-043: Unknown joint type in a constraint file divides by zero.** A constraint file whose name maps to no joint type logs a warning, sets the record size to 0 and then computes the record count as file size divided by that size. *Effect:* Integer division fault when loading such a file. *Fix:* skip the file after the warning. Where: src/EngBase/EngBaseEngine.cpp:1127 `ParseConsConstraints` / `ApplyConsFileRecords`; retail FUN_06620500 (06620a79 `div ebp`)

- **EN-045: Mixer playback snapshot has no bound.** The nodes of one bind key's list are copied into a stack array of 0x140 pointers with no limit test. *Effect:* A list of more than 320 nodes overruns the stack array. *Fix:* stop at 0x140. Where: src/EngBase/EngBaseMixer.cpp:568 `MixerWalkPlayback`; retail FUN_066152d0 (066152f0)

### Part 7: alchemy.dll

- **EN-015: Attaching a node with no filter faults on a null parent.** The filtered attach asks a global filter callback for the parent; with no callback installed the parent is null, and the attach routine calls virtual functions on it straight away. *Effect:* Calling the filtered attach without a filter crashes. *Fix:* return failure when no parent results. Where: src/alchemy/alchemy_alchemy.cpp:503 `FAlchemy::AttachNodeFiltered`, then 476 `AttachNode`; retail LAB_06201ed0, FUN_06201e00

- **EN-019: Removing an associated field walks the caller's stack.** The routine that is meant to erase one entry from the vector of fields starts its shift loop at the address of its own by-value argument instead of at the matching vector element, and stops when that address plus one equals the vector end, which it never does. The loop then shifts and releases memory on the stack. *Effect:* Calling it corrupts the stack, and the port reproduces this with optimizations and runtime checks turned off for the function. *Fix:* search the vector for the field and erase it; risk: none, nothing calls it. Where: src/alchemy/alchemy_genericfx.cpp:1229 `FGenericFxObjectBase::RemoveField`; retail FUN_06244430 (iterator is `&arg`, compare with the vector end at +0xa0)

- **EN-024: Effect node lookup reads past the array on a miss.** The loop over node records finishes and the function returns the node member of the element the iterator ended on regardless of whether it found anything, so a miss returns the node of the one-past-the-end record. *Effect:* An effect that names a parent or associated node id that does not exist attaches to whatever follows the array in memory (garbage), and can crash. *Fix:* return null on a miss. Where: src/alchemy/alchemy_effectobject.cpp:729 `FFxEffectObject::FindNodeById`; retail FUN_0621eed0 (0621f2f4..0621f30a)

### Part 7: Thorn.dll

- **EN-051: Thorn save buffer overruns on text longer than its capacity.** The buffer is flushed only when the length would exceed the capacity and the text is then copied unconditionally. *Effect:* Text longer than the buffer capacity overruns the heap buffer. *Fix:* grow or reject. Where: src/Thorn/ThornSceneSave.cpp:183 `SaveBufAppendText`; retail FUN_06f2cda0

### Part 7: ReadFile.dll

- **EN-039: Opening a "DOS" file child skips the null test.** The new file system object is dereferenced without testing the allocation. *Effect:* Crash on allocation failure only. *Fix:* test the pointer. Where: src/ReadFile/ReadFile.cpp:1858 `CreateRelative`; retail 06B74758

### Part 7: dacom.dll

- **EN-052: CRC over a pointer range never ends.** The two-pointer CRC loop has no end test; only Begin == End returns 0. *Effect:* Any non-empty range runs until memory faults. *Fix:* loop while Cursor != End. Where: src/dacom/dacom.cpp:809 `DACOM_CRC::GetCRC32(Begin, End)`; retail export 065b4390 to FUN_065b60b0

### Part 7: luaprofile

- **EN-053: Profile section handle allocation unchecked.** The handle for a table section is stored into without a null test after allocation. *Effect:* Crash on allocation failure only. *Fix:* test the pointer. Where: src/luaprofile/luaprofile.cpp:459 `FLuaObject::OpenSection`; retail LAB_06801250

## 8. Retail oddities without effect

Code that looks wrong, is retail, and changes nothing. Proposed: keep all, no deviation entries.

### Part 8: freelancer.exe

- **CA-021: List box hover test ignores the scroll offset.** The row under the cursor is compared with the item count before the first visible row is added, so a scrolled list accepts rows that are past its end. *Effect:* In a scrolled list the hover index can point past the last item. Nothing breaks: drawing stops at the item count and `MouseEvent` (list_box.cpp:286-287) resets a selection past the end to -1, so a click below the last item just selects nothing. Where: src/freelancer/Client/Interface/list_box.cpp:137 `ListBox::Update`; retail LAB_005a2230 (005A233C `cmp eax,[edi+8A4h]`)

- **CA-025: Key modifier byte carries bits of a pointer.** The modifier byte is built on top of the low byte of the key record pointer argument masked with 0xe0, so bits 5 to 7 are address bits. Only bits 0 to 4 are defined (released, pressed, shift, control, alt). *Effect:* None seen: handlers test single bits 0..4 only (searched the interface for whole-byte compares of `*Modifiers`). Where: src/freelancer/Client/Interface/win3d.cpp:804-805 `Win3DDispatchKey`; retail FUN_0059dfd0 (0059DFD3 `mov al,[esp+10h]; and al,0E0h`)

- **CA-040: Escape closes some dialogs on press and others on release.** The key modifier byte has bit 1 set for a key-down event. The ship trader acts when it is set (`test byte [eax],2; je` skips), the network wait dialog and the server filter dialog act when it is clear (`test byte [eax],2; jne` skips). So Escape closes the ship trader when pressed and the other two when released. *Effect:* Escape behaves slightly differently between dialogs; the key release that follows a press-closed dialog can reach the window underneath. Where: src/freelancer/Client/NeuroNet/Economy/nn_ship_trader.cpp:613 `NnShipTrader::KeyEvent`; src/freelancer/Client/NeuroNet/Dialogs/nn_network_operation.cpp:101 `NnNetworkOperation::KeyEvent`; src/freelancer/Client/Interface/server_filter_dialog.cpp:324 `ServerFilterDialog::KeyEvent`; retail LAB_004b89a0, LAB_00472450, FUN_00563530

- **CB-003: Used-item price rounded three different ways in list, sale and loadout value.** A used, non-combinable item is worth 30 percent of the market price. The inventory list applies the rate to the health-scaled, truncated price and adds 0.49998999 (constant at 0x005d1910). The sell action and the loadout resale value add a different constant (0.49999, 0x005d1914) to the unit price first and scale by health and count afterwards; the resale value also truncates the unit price before multiplying. *Effect:* The price shown in the list for a damaged item can differ from the credits paid when it is sold, and from the trade-in value used by the ship dealer, by a credit or so. Where: src/freelancer/Client/NeuroNet/Economy/nn_inventory.cpp:4069 `NnInventory::RefreshItemList` (list price); :1513 `NnInventory::SellSelected` (cash received); :698 `NnLoadoutResaleValue` (trade-in value); retail FUN_0047d2f0 0x0047d70e, FUN_0047eea0, FUN_004c6f70

- **CB-008: Mission vendor counts offers of the room's base but lists the current base's.** `Create` counts the mission offers of the base of the current room (via the client location object) to decide between the "no missions" text and the list. `LoadOffers` then reads the offers of the base held in DAT_0066873c (the current base). *Effect:* Nothing when the two bases are the same, which is the case when docked; if they ever differ the vendor shows an empty list under a non-empty count or the reverse. Where: src/freelancer/Client/NeuroNet/Missions/nn_mission_vendor.cpp:215 `NnMissionVendor::Create` (count) and :396 `NnMissionVendor::LoadOffers`; retail 0x0048b8d1 and FUN_0048c770 0x0048c788

- **CB-030: Targetable objects destructor clears its text strings twice.** Each font string is cleared once at the start of the destructor body and cleared and destroyed again in the member destructor sequence; the port repeats this (explicit `ClearContents` then `Destroy`, then the member destructors on empty strings). *Effect:* None: the second clear works on an empty string. Where: src/freelancer/Client/Space/HUD/hud_targetable_objects.cpp:315 and :355 `HudTargetableObjects::~HudTargetableObjects`; retail FUN_004ea7b0

### Part 8: Common.dll

- **CO-008: Docking and launch behaviours test a watcher pointer minus eight against null.** A watcher's payload pointer sits eight bytes into the watched object, so the code steps back eight bytes to reach the object and compares the result with null. Because the payload pointer was just tested against null, the second test is never true. *Effect:* None; the test is dead and costs nothing. Where: src/Common/AI/Behaviors/common_dockbehavior.cpp:149 `DockBehavior::Update`; :226 `DockBehavior::OnResult`; :347 `DockBehavior::RecomputeApproach`; :932 `DockBehavior::RefreshApproachState`; src/Common/AI/Behaviors/common_launchbehavior.cpp:198 `LaunchBehavior::Update`; :459 `LaunchBehavior::StartLaunchSequence`; src/Common/AI/common_behaviormanager.cpp:1077 `IBehaviorManager::UpdateBehaviorTick`; retail "-8 header" idiom

- **CO-009: Munition-hit event only reads its payload.** Retail's handler for this event calls a function that is an identical-code-folded `RET 4` and does nothing with the event data, but the call site still dereferences the data pointer. The port reads the dword into a volatile local to keep the same fault behaviour. *Effect:* None for a valid payload; a null payload faults, as in retail. Where: src/Common/AI/common_behaviormanager.cpp:1735 `IBehaviorManager::OnEvent` (munition hit case); retail .text:062ed730

- **CO-024: Solar with no type bits counts as a system gate.** The test is "the type bits are a subset of the gate mask" (`AND ECX,0xc40; CMP EAX,ECX; SETZ`) rather than "any gate bit is set". A solar with type bits 0 therefore passes, and one with only one of the gate bits passes, as intended. *Effect:* A solar with no type bits runs the system gate open/close update and counts as a gate, which has no visible effect unless such a solar exists. Where: src/Common/Objects/common_csolar.cpp:259 `CSolar::is_system_gate`; retail 0629a800

- **CO-030: Rect to RECT conversion subtracts two from the extent.** A rectangle given as left, top, width, height becomes a RECT with right = left + width - 2 and bottom = top + height - 2, and the reverse conversion adds 2. The view-rectangle conversion `Rect_to_ViewRect` uses -1 (inclusive edges); the RECT conversion neither matches a half-open RECT (-0) nor inclusive edges (-1). *Effect:* Rectangles that go through a RECT lose one extra pixel on the right and bottom edge compared with the inclusive convention. Where: src/Common/Text/common_rect.cpp:182 `Rect_to_RECT`; :193 `RECT_to_Rect`; retail 0631e580, 0631e5b0

- **CO-033: System connection getter returns false even after copying the record.** The function copies the connection record when the index is in range and then returns false on every path, `XOR AL,AL`. Both callers read the record from the out parameter and do not use the return value. Where: src/Common/Universe/common_universe_system.cpp:319 `SYSTEM::GetConnection`; users src/Server/server_pub.cpp:310, src/freelancer/Client/NeuroNet/NavMap/nn_navmap_panels.cpp:61; retail 0633b7b0

- **CO-047: Unused-object scan advances its cursor before testing it.** In the first pass the cursor is advanced to the next object before the test for a null current object; in the second pass the null test comes first. The walker accepts a null argument and restarts at the root, so a null cursor yields the first object instead of ending. *Effect:* The scan order differs slightly from the second pass; nothing is skipped or checked twice in a harmful way. Where: src/IVP/ivp_physics/ivp_cluster_manager.cpp:316 `IVP_Cluster_Manager::check_for_unused_objects`; retail FUN_0634b230 (0634b268..0634b278, 0634b2bc..0634b2c6)

- **CO-048: Ledge soup compile ignores the result of building the compact surface.** `BuildCompactSurface` returns a status that is ignored; the compile goes on to build the tree and read the surface pointer unconditionally. A failed allocation would crash there. Where: src/IVP/ivp_compact_builder/ivp_surface_builder_ledge_soup.cpp:1449 `IVP_SurfaceBuilder_Ledge_Soup::Compile`; retail FUN_0636a0b0 (FUN_0636b190 then FUN_0636b740)

- **XS-010: Switches that retail tests but never sets.** Each of these one-byte members is read and changes behaviour when non-zero, but no retail code ever stores a non-zero value: a behaviour "disabled" switch every readiness test honours, two evade switches that skip the dodge or the break phase, a face switch for aiming with an explicit up vector, a mission switch that drops FAIL requests, and a lock that refuses jettison. They were named in phase 14 from what their readers do. *Effect:* None: the code behind each switch never runs in the stock game. The names describe behaviour nobody has seen. Where: src/Common/AI/common_behavior.h:389 `Behavior::bDisabled`; src/Common/AI/Behaviors/common_evadebehavior.h:125 `EvadeBehavior::bSkipDodge` / `bSkipBreak`; src/Common/AI/Ideas/common_idea.h:623 `FaceIdea::bUseUpHint`; src/Content/Missions/MissionScript.h:225 `FMissionScript::bIgnoreFail`; src/freelancer/Client/NeuroNet/Economy/nn_inventory.h:325 `NnInventory::bJettisonLocked`

- **XS-011: Gun group retarget drops the target's type.** On a new target, retail asks for the target's object type and discards the result. Three readers test the member at +0x10 for the loot and asteroid type bits, but nothing ever writes it. The likeliest reading is a store into +0x10 that was lost in the shipped build; the port reproduces the dropped result. *Effect:* The loot / asteroid special handling in the gun group fire code never applies, in retail and in the port. Where: src/Common/AI/common_sysmgr_gungroups.cpp:326 `SystemManagerGunGroupManager::Retarget`; src/include/common_systemmanager.h:714 `TargetType`; retail FUN_062e9ae0

### Part 8: Content.dll

- **GA-018: Random mission ship group spawn at a dock is dead and unchecked.** When the group has a dock target the function returns right after creating the ships and records nothing. The group name and arrival object id that would set a dock target are zeroed by the constructor (06f865e0) and never written in the random mission code, so the branch never runs. The record loop that follows walks the created-ship list in step with the record vector with no end test. *Effect:* None today; if a ship fails to be created, the loop would dereference the end node of the list. Where: src/Content/RandomMissions/RandomMissionMachine.cpp:1802-1812 `FRmRuntimeMachine::SpawnShipGroup`; retail 06f915a0 (cmp edi,ebp; jne 06f92320)

### Part 8: RemoteServer.dll

- **GA-049: Connect password is stored and never used.** `IServer::Connect` passes its `unsigned short*` second argument (called `Password`) as the second parameter of `AddConnectAttempt`, which dalib_net.h names `Port`. `ProcessConnectAttempt` forwards it, and `ConnectToServer` never reads it. The type mismatch is hidden by a `reinterpret_cast<wchar_t*>`. *Effect:* Whatever the caller passes there has no effect on the connection; the default port string is also unused. Where: src/RemoteServer/RemoteServer_main.cpp:236 and :241 `FRemoteServerImpl::Connect`; src/DALib/CDPClient.cpp:116 `CDPClient::AddConnectAttempt` (parameter `Port`) and :136 `CDPClient::ConnectToServer` (second argument unused); retail dalib.dll `CDPClient::ConnectToServer` @ 065c2610

### Part 8: RendComp.dll

- **EN-007: Vertex compaction fallback for private vertices never runs.** The copy of the shared vertex descriptor runs only when the compaction call returns 1, but that function only returns 0 or -1. A group with nothing to compact therefore keeps the freshly created empty descriptor. *Effect:* No visible effect for groups that have vertices to compact; a group with none keeps an empty vertex set. Where: src/RendComp/TriMeshArchetype.cpp:2213 `FTriMeshGroup::PrivatizeVertices`; retail FUN_06c27aa0 (`call 06C26700; cmp eax,1; jne`)

### Part 8: Shading.dll

- **EN-035: Bt detail material schema writes a fourteenth entry over the Atmosphere schema.** The schema array has 13 records but the material serves 14 parameter ids; the fourteenth descriptor ("DetailTexture V Address Mode") is written over the first record of the Atmosphere schema (flags, name, metadata). *Effect:* The first descriptor of the Atmosphere material schema is replaced by this one in the property listing; the materials themselves are not affected. Where: src/Shading/Material.cpp:964 `InitializeBtDetailPropertySchema` / `AssignOverlappingZeroAddressMode`, `FBtDetailMapMaterial::GetParameterAddress` at 3492; retail 06eb4d94, 06eb4d99

### Part 8: alchemy.dll

- **EN-014: Particle draw leaves texture-stage state changed.** BeginDraw saves six render states and sets four render states plus the texture-stage 0 and 1 operations, the texture address modes and unsets the texture on stage 1. EndDraw restores only the six saved render states, not the stage states or the stage 1 texture. *Effect:* After the particle pass the texture stage state stays as particles set it (stage 0 modulate, clamp addressing, stage 1 disabled); later drawing has to set its own stage state, which the engine's materials do. Where: src/alchemy/alchemy_alchemy.cpp:127 `ApplyParticleDrawRenderState`; retail FUN_0623f450, restore at EndDraw 06201bef

- **EN-025: Effect duration walk evaluates children twice.** When the first evaluation of a child subtree is not smaller than the running maximum, the whole subtree is evaluated a second time. *Effect:* Same result, doubled work per level; deep effect trees cost up to 2^depth. Where: src/alchemy/alchemy_effectobject.cpp:508 `FFxEffectObject::ComputeMaxSubtreeDuration`; retail FUN_0621ee50

- **EN-026: Effect nodes of matching bits are submitted once per bit.** Three independent tests (emitter, field, appearance) each submit the node, so a node that matches several bits is submitted several times. *Effect:* None: a node is only one class. Where: src/alchemy/alchemy_effectobject.cpp:364 `FFxEffectObject::DispatchFlagsToAlchemy`; retail FUN_0621fba0

### Part 8: Deformable2.dll

- **EN-010: Deformable component init uses a pointer value as the update rate.** If the first query for the profile parser reports success but returns a null pointer and the second query fails, the code uses the second query's out pointer (the value it holds, 0 or garbage) as the rate to apply. *Effect:* Only reachable if the DACOM manager reports a successful query without an interface, which does not happen; nothing visible. Where: src/Deformable2/Deformable.cpp:716 `FDeformableObject::ApplyCreateInstanceInit`; retail FUN_065f1900 (065F1B23 `mov esi,[esp+54h]`)

- **EN-011: Missing-material warning prints placeholders instead of names.** When a material cannot be found, retail's FDUMP warning formats "couldnt find material %s for %s" with the literal "???" and an empty string rather than the material and part names. *Effect:* Log lines say "couldnt find material ??? for " so the material name is not in the log. Where: src/Deformable2/DeformablePartArchetype.cpp:155 `FMeshArchetype::LoadFaceGroups`; retail 065F7A11 (pushes 066031AC and 066027E0)

### Part 8: Thorn.dll

- **EN-048: Thorn event debug names do not follow the type numbers.** The table of names in the diagnostic lookup has the retail order, in which entries 6..12 do not follow the kThornType* numbers, so the name logged for those types is wrong. *Effect:* Failure messages such as "Failed to create event of type 6(...)" show the wrong event name. Where: src/Thorn/ThornScene.cpp:1583 `ThornEventTypeDebugName`; retail FUN_06f27bf0 (table 06f5e1e8)

- **EN-050: Scheduling an event for a missing entity registers a null entity.** The primary entity is looked up with map operator[] semantics so a missing entity leaves a null entry in the registry; the event is skipped. *Effect:* Later lookups find a registered null entity. Where: src/Thorn/ThornScene.cpp:1268 `FThornScene::DispatchWindow`; retail FUN_06f3ba50

- **EN-059: Thorn light, subtitle and user-event controls never exist in retail.** The three interface names occur only in thorn.dll; freelancer.exe's objects answer E_NOINTERFACE and the script engine QI table lists only three interfaces, so the light, subtitle and user-event paths are never taken. The trailing slots 15..19 of ILightControl and 5..15 of the others have neither caller nor callee, so their signatures are unknown. *Effect:* Light, subtitle and user-event script events do nothing in the stock game. Where: src/include/thorn_controls.h:153 `ILightControl` and `ISubtitleControl` / `IUserEventControl`; retail thorn.dll QI table 06f5b010

## 9. Wrong or misleading names and comments

The code is right; the text around it is not. Proposed: correct all in one pass, checked with the code comparison.

### Part 9: freelancer.exe

- **CA-041: Orphan address comments in the nebula header.** Six one-line comments (`// FUN_00550180`, `// FUN_00550240`, ...) sit after the `G_CloudsMath` declaration with no declaration beside them; they are left over from converted declarations. *Effect:* Misleading to a reader; nothing else. *Fix:* Delete the six lines or attach them to the functions they name. Where: src/freelancer/Client/Space/Environment/nebula.h:135-140

- **CB-035: Reputation colour comment says nothing sets the trade request bit.** The comment says no instruction in the executable sets bit 2 of `ShipFlags`. It is set at client_iclient.cpp:606 (FUN_005a61c0) as `kShipFlagTradeRequest` and cleared at :619. *Effect:* A reader would think the purple trade-request colour can never show. *Fix:* Reword the comment. Where: src/freelancer/Client/Space/HUD/hud_target_base.cpp:1221 `HudReputationColor`

- **CB-036: Equip light comment names an enumerator that does not exist.** The comment calls effect type 0x2e "EFT_EQUIP_LIGHT"; the enumerator in the tree and the retail table row is `EFT_FLASHLIGHT` (used at line 266). *Fix:* Reword the comment. Where: src/freelancer/Client/Space/Effects/client_equip_fx.cpp:75

- **CB-037: Asteroid cube vertex comment lists a specular colour.** The comment says the 0x2c-byte vertex is "pos/nrm/diff/spec/uv". FVF 0x252 is position, normal, diffuse and two texture coordinate sets; there is no specular, and the struct offsets (normal +0xc, diffuse +0x18, tex +0x1c) agree. *Fix:* Reword the comment. Where: src/freelancer/Client/Space/Environment/cli_asteroid.cpp:2001 `kCubeVertStride`

- **CB-038: Exhaust effect locals named differently from the ini keys they hold.** The local names do not match the ini field they read (offsets +0x9c, +0xa0, +0xa4, +0xa8 are retail's). *Effect:* None; a reader looking for the trail effect finds the flame effect. *Fix:* Rename after the fields. Where: src/freelancer/Client/Space/Effects/client_equip_fx.cpp:1540 `TrailId` (flame_effect), :1546 `NpcId` (trail_effect), :1552 `PlayerId` (trail_effect_player), :2333 `BackfireId` (cruise_disrupt_effect) in `CliEngineAttachExhaustEffects` and the engine init

- **CB-047: Trade quantity key handler calls the release bit "down".** Bit 0 of the key modifier byte is the key-release event (`kWin3DKeyReleased`, Interface/win3d.h:68) and bit 1 the press; the local `bDown` and the comment "key down" name bit 0 the wrong way round. The numeric `Mods & 1 / 2` tests were kept for this reason. *Effect:* None; the code is right. *Fix:* Rename to `bReleased` and use the enumerators. Where: src/freelancer/Client/NeuroNet/Economy/nn_trade.cpp:737 `NnTrade::KeyEvent` (`bDown`)

### Part 9: Common.dll

- **CA-044: Loot-acquired payload comment lists the wrong field order.** The comment says the payload is `{loot, ship, good, sub-object, count}`. The struct is loot id, ship id, a 16-bit sub-object id, an unused 16-bit pad, good id, count. *Effect:* A reader of the enum is misled about the order. *Fix:* Correct the comment to the struct's order. Where: src/include/server_controller.h:54 (`LootAcquired = 0x18`); the real layout is `FLootAcquiredEvent` in src/include/server_gameobject.h:261-269

- **CO-035: Header comments cite a listing file that no longer exists.** Nine comments give retail addresses as `Common.dll.txt:<address>`. The listing in the repository is `references/ghidra_export/common.dll.asm`; the addresses are right but the file name is not. *Effect:* A reader looking for the cited listing does not find it. *Fix:* Replace the prefix with the address only (or `common.dll.asm`). Where: src/include/common_reputation.h:58; :63; :67; :71; :228; :264; :451; :457; src/include/common_text.h:100 (comments beginning `Common.dll.txt:`)

- **XS-012: Names that say something the code does not back.** Four names found wrong or unproven while naming their neighbours. `QueueLink` is said to link queued packets, but the queues are deques and nothing touches +0x08. `environment_name` and `client_data` hold the physics licence name and key that `create_environment` passes ("digitalanvil" and a number), which the Ipion SDK calls the customer name and code. `FEngineJointBlock::Axis` is an axis for hinge joints but holds a limit pair for sphere joints. `MoveIdea::SetEnabled` has its name from another class that shares the same folded code; on `MoveIdea` it stores a byte nothing reads. *Effect:* None at run time. A reader is told the wrong thing. *Fix:* Rename or comment the four: an unnamed field for `QueueLink`, the SDK's licence names for the two environment members, a note on `Axis` for sphere joints, and a neutral name for the `MoveIdea` setter. Where: src/include/server_types.h:347 `CDAPacket::QueueLink`; src/IVP/ivp_physics/ivp_environment.h:453 `IVP_Environment::environment_name` / `client_data`; src/include/engine/engbase.h:64 `FEngineJointBlock` (member `Axis`); `MoveIdea::SetEnabled` in src/Common/AI/Ideas/common_idea.h

### Part 9: Content.dll

- **CB-048: NPC flee-to-object state named "Type3" is a dock request.** `SetFleeObject` with `bType3` sets state 3, and the request answers `FleeDestDock` (dock with the object under the Dock behavior); the plain object state answers `FleeDestObject` (go to the object). The names do not say that. *Fix:* Rename (`bDock`, `kFleeStateDock`). Where: src/Content/NPCs/NpcShip.cpp:652 `FContentNpcShip::request_flee_destination` and :730 `SetFleeObject(..., bool bType3)`; src/Content/NPCs/NpcShip.h:176 `kFleeStateObjectType3`

- **GA-026: Loot record state 4 is named "destroyed other" but means tractored.** The enum comment says state 4 is a loot record's message 0x39 with any other cause. The only producer sets it for every destroy cause that is neither vanish (0) nor fuse (1); in practice that is cause 2, a crate tractored in (DestroyType, server_cobject.h:28-30). The vignette tests it together with the holder id to detect "a player picked up the critical loot". *Effect:* A reader would expect a destroyed loot item; the state really means "taken by a player". *Fix:* Rename to a "tractored" name and fix the comment. Where: src/Content/RandomMissions/RandomMissionMachine.h:126 `RmRecordDestroyedOther`; used at RandomMissionMachine.cpp:871 and RandomMissionVignette.cpp:1578

- **GA-027: Mission nav path state 4 is described as docked.** State 4 is entered from message 2 (BaseExit) and message 0x16 (TradelaneEnter) when the path timer is running, and left on TradelaneExit or SpaceEnter. The enumerator is named `kNnPathDocked` and the member comment says "docked (msg 2 / 0x16)", which fits neither a base exit nor a trade lane ride well. *Effect:* A reader looking for dock logic is misled; the code is right. *Fix:* Rename to something like "timer suspended". Where: src/Content/Missions/MissionObject.h:604 (comment on `FMissionNnPath::State`) and :569 `kNnPathDocked`; src/Content/Missions/MissionObject.cpp:3280-3288; retail FUN_06f1be20

## 10. Declarations whose type does not match the use

Proposed: retype where the compiled code stays the same; the rest stays and keeps its note.

### Part 10: freelancer.exe

- **CA-042: Text control trim values are stored as int but hold floats.** Property 0x23 stores its two arguments as `int`, but they are the raw bits of two float trim values that are handed on as `void*` to `FFontStringDrawOrigin::DrawChildren` (whose pointer parameters carry floats). *Effect:* None at run time; the declaration hides what the members hold. *Fix:* Declare them as float and pass the bits through a named helper. Where: src/freelancer/Client/NeuroNet/Controls/nn_text_control.h:126-127 `NnTextControl::TrimLeft` / `TrimRight`; set at nn_text_control.cpp:869-870, used at :807-808

- **CB-041: Render slot body typed on the base camera but used on HUD cameras.** The function takes an `FSpaceCamera*` but is the draw slot of three `FHudCamera` subclasses and casts its parameter to `FGameCamera*` and `FHudCamera*` to call `DrawScene` directly. The two `DrawScene` bodies ignore their `LayerFlags` and `Param2` as retail does. *Effect:* None; the signature hides which classes can reach it. *Fix:* Make it a member of a shared HUD-camera base or take `FHudCamera*`. Where: src/freelancer/Client/Space/space_scene_obj_draw.cpp:2505 `SpaceCameraRenderSlot78`; retail FUN_0051b250

- **CB-043: Effect list clear filter is an effect type id typed as a pointer.** The filter is compared with the first dword of the effect arch record (`FEffectArch::EffectType`, an int) through a `void*` cast, and the trade lane code passes the integer 0x28 cast to a pointer. In retail the test is `*(int*)Arch == param_1`. *Effect:* None at run time; the declaration hides that the filter is an effect type id. *Fix:* Declare the parameter `int EffectType` and compare with `Arch->EffectType`. Where: src/freelancer/Client/Space/Effects/cli_launcher.cpp:320 and :334 `CliEffectListClear` (parameter `ArchFilter`); src/freelancer/Client/Space/Effects/tradelane_fx.cpp:1397 (passes 0x28 cast to a pointer); src/freelancer/Client/Common/Graphics/vis_effect_arch.h:76 `FEffectArch`

- **CB-044: Camera flag read through the camera interface by raw offset.** `DrawClouds` reads byte 0xbc of the `ICamera*` it is given; that byte is `FSpaceCamera::bCut` (the camera jumped this frame), a field of the derived class. The two `Is...CameraCurrent` functions compare the listener `ICamera*` with a `void*` made from the `FSpaceCamera*` (an implicit conversion would adjust the pointer; the comparison relies on the interface sitting at offset 0). *Fix:* Take `FSpaceCamera*` in `DrawClouds` and compare after a proper cast. Where: src/freelancer/Client/Space/Environment/texture_panels.cpp:1235 `FNebulaClouds::DrawClouds`; src/freelancer/Client/Space/Cameras/space_camera.cpp:636, :643 `IsFirstPersonCameraCurrent`, `IsDockingCameraCurrent`

- **CB-045: Script camera setup converts the watched object by raw offset.** The object is converted to its watchable base with a byte offset instead of an implicit conversion, because the conversion changed how `SetupSpaceScriptCamera` was inlined into the caller. *Fix:* Use the implicit conversion once the inlining no longer matters. Where: src/freelancer/Client/Space/Cameras/space_camera_script.cpp:355 `FScriptCamera::Setup` (uses `kWatchableOffset`)

- **XS-001: Room ambient colour is declared float but used as integers.** A Thorn scene keeps an ambient colour of three values at +0x6c. The room code reads them as integers 0..255 and divides by 255; the scene class declares them `float Ambient[3]` and its two accessor slots (23 and 24, which nothing in the exe calls) take `float*`. The values arrive by a plain copy from the scene's description block, so the copy does not show the type; the only code that computes with them treats them as integers. *Effect:* None at run time: all accesses are copies or the integer read. A reader of `FThorn_Scene` is told the wrong type, and the room code needs a byte-offset cast to read it. *Fix:* Declare `int Ambient[3]`, give slots 23 / 24 `int` pointers and type `FRoomObject::AmbientSource` as `FThorn_Scene*`; expected to compile to the same code (copies), to be confirmed with the code comparison. Where: src/freelancer/Client/GameFlow/Thorn/gf_thorn_scene.h:48 `FThorn_Scene::Ambient`; src/freelancer/Client/GameFlow/room_control.cpp:1895 `FRoomObject::GetAmbientOverride`; retail FUN_00559590

- **XS-008: Text render attributes are 4 bytes in the port and 8 in retail.** The port declares `TextRenderAttributes` as one dword. In retail the two attribute templates of the text button lie 8 bytes apart and the button reserves 8 bytes per attribute member, of which copies move only the first dword. The port makes up the difference with a separate unnamed member (`Field4c4`) behind the 4-byte struct. *Effect:* None at run time: the offsets are right and the second dword is never read. Other classes that hold a `TextRenderAttributes` followed by a pad may have the same split and are harder to recognise as one member. *Fix:* Give `TextRenderAttributes` its second dword and remove the separate pads where one follows; this changes the struct's size, so every holder needs its offsets re-checked with the code comparison. Where: src/include/common_text.h:372 `TextRenderAttributes`; src/freelancer/Client/Interface/UIPage/ui_text_msg_button.h:47 `UiTextMsgButton::Field4c4`; retail templates DAT_0067dbac / DAT_0067dba4

- **XS-013: Members that hold a float or a pointer but are declared as integers.** The phase 14 naming pass found members whose declared type is an integer although the value is a float (the four cited, plus the `XBits` / `YBits` / `ZBits` triples of `FRpcDirectiveBlock` and `FPayloadServerFourDwords`, which are one vector each) or a pointer (`FTextureQuery::Name` is a `char const*` in an `unsigned long`; `IVP_Anchor::l_anchor_object`, `IVP_Object_Polygon_Tetra::extra_points` and `IVP_Core_AxisLock::FixWheelConstraint` are pointers to physics classes). Three mission members (`ActDockRequest::Field_0x10`, `FMissionObject::Field_0x38`, `FMsnNpc::Field_0x0C`) are `ID_String` objects in retail. *Effect:* None at run time: the bits are copied unchanged. The code needs casts or bit copies where it uses the values, and the declarations mislead. *Fix:* Retype each member; a retype can change the compiled code (float copies go through the FPU), so each one needs the code comparison and may have to stay as it is. Where: src/freelancer/Client/NeuroNet/nn_player_info.h:42 `FNnPlayerStatsBlock::TotalCashEarned`; src/freelancer/Client/GameFlow/gf_object_ship.cpp:132 `FEngineSoundKey::AttenuationDb`; src/include/server_pub.h:629 `Audio::Tryptich::FadeBits`; src/include/engine/engbase.h:64 `FEngineJointBlock::Min2` / `Max2`

### Part 10: Common.dll

- **CO-061: Friction synapse stored in a field typed as a real synapse.** The address of a friction synapse node (`Next1` / `Next2`) is stored in `IVP_Cache_Ledge_Point::synapse`, which is typed `IVP_Synapse_Real*`. The two layouts differ (the real synapse has a vtable pointer). The comment says no leaf function reads it. *Effect:* None as long as nothing dereferences the field; a later reader that does would see the wrong layout. *Fix:* Type the field as a union or `void*`. Where: src/IVP/ivp_collision/ivp_contact_frame.cpp:377 and :385 `IVP_Contact_Point::UpdateContactFrame` (cache ledge point set-up); `IVP_Cache_Ledge_Point::synapse`

- **CO-062: Default surface manager returns a zeroed block typed as a ledge.** The default surface manager allocates 0x20 bytes, zeroes them, and returns the block from `get_single_convex()` typed as `IVP_Compact_Ledge*`, although a zero record is not a valid ledge. Retail does the same. Where: src/IVP/ivp_physics/ivp_real_object.cpp:1023 `IVP_SurfaceManager_Default::IVP_SurfaceManager_Default`; `get_single_convex`

- **XS-006: Camera orientation getter is declared as nine floats but read as twelve.** `ICamera::GetOrientation` is declared to return a pointer to a 3x3 `Matrix`, and its comment says "nine floats". Two callers cast the result to a `Transform` and read the three floats behind the matrix as the camera position. That works because both camera classes store the position directly after the orientation. *Effect:* None in the game. The declaration tells a reader, and any new camera class, that only nine floats are there. *Fix:* Declare the return type `Transform const*` (or say in the comment that the position follows) and drop the two casts; the code comparison decides whether the compiled code stays the same. Where: src/include/common_misc.h:539 `ICamera::GetOrientation`; src/Common/Core/common_misc.cpp:1028 `get_projected_bounding_sphere`; src/alchemy/alchemy_appearances.cpp:3932 `FLBeamAppearance::FillRibbon`

### Part 10: RP9.dll

- **EN-061: Texture handle holds a cube texture behind a 2D pointer.** The member is `IDirect3DTexture9*` but holds an `IDirect3DCubeTexture9*` when `Extra == 1`. *Effect:* None; accesses go through the cast. *Fix:* union or two members. Where: src/RP9/RP9.cpp:503 `FRp9TextureHandle::Texture` (casts at 861, 886, 6985)

### Part 10: EngBase.dll

- **XS-003: Joint block tail has two layouts, one declared.** The engine's joint record ends with seven dwords at +0x40. EngBase and Common use them as a rotation axis plus one minimum and maximum angle (a hinge). The character code in Deformable2 reads the same seven dwords as three pairs of limits: roll at +0x40 / +0x44, yaw at +0x4c / +0x50, pitch at +0x54 / +0x58. The struct declares only the hinge form, so the character code indexes a `float*`. *Effect:* None at run time; the tail is evidently a per-joint-type union and each side reads its own kind of joint. The declaration hides the second form. *Fix:* Declare the tail as a union of the hinge form and a three-pair limit form, and use the members in Deformable2. The code comparison decides whether it compiles to the same code. Where: src/include/engine/engbase.h:59 `FEngineJointBlock`; src/Deformable2/DeformIK.cpp:667 `IkEulerOutOfRange`, :941 `IkEulerClamp`; src/Deformable2/DeformableObject.cpp:1075

- **XS-015: The same retail struct is declared more than once under different names.** The aim descriptor handed to the deformable interface is declared once in the shared header and again, with other member names and a longer tail, inside Deformable2. The 20-byte DACOM aggregate descriptor is declared three times: in dacom.h and as local mirrors in Thorn and in the client's script camera. *Effect:* None at run time: the layouts agree. A member named in one copy stays unnamed in the others, as happened in phase 14. *Fix:* Use the shared declaration in each place and delete the mirrors; expected to compile to the same code, to be confirmed with the code comparison. Where: src/include/engine/engbase.h:475 `FDeformAimDesc`; src/Deformable2/DeformableObject.cpp:939 `FAimDesc`; src/include/dacom.h:52 `FAGGDESC14`; src/Thorn/Thorn.h:34 `FThornAggDesc14`; src/freelancer/Client/Space/Cameras/space_camera_script.cpp:424 `FScriptAggDesc`

### Part 10: Thorn.dll

- **EN-060: Light colour getter declared as float, setter as int.** SetColor takes `int*` and the compact light record read back is converted with integer loads (`FThornLightProps::Color` is `int[3]`), yet GetColor is declared with `float*` and callers cast. *Effect:* None at run time (same width); misleading declaration. *Fix:* declare `int*`. Where: src/include/thorn_controls.h:162 `ILightControl::GetColor(float* OutRgb)`; call sites src/Thorn/ThornEvent.cpp:979, 1878, 5329, 5344 (cast)

## 11. Code without a caller

Proposed: one decision on whether helpers that exist only in the port are removed; functions that exist in retail stay.

### Part 11: freelancer.exe

- **CA-038: Trade equipment list single-item refresh has no caller.** The one-item path is retail's own branch, kept for fidelity, but every caller in the client passes -1 (trade_equip_list.cpp, nn_trade.cpp). Where: src/freelancer/Client/NeuroNet/Economy/trade_equip_list.cpp:594-605 `CTradeEquipList::Refresh` (branch for `Index >= 0`); retail FUN_004bf850 (`TEST EAX,EAX; JGE 004bfa27`)

### Part 11: Common.dll

- **CO-029: Equipment status constructor has no caller.** The port of retail's out-of-line constructor of the equipment status record is defined but nothing in the tree calls it, and it is not declared in a header. *Fix:* Delete it, or keep it as a record of the retail function. Where: src/Common/Objects/common_iobjinspectimpl.cpp:1496 `InitEquipStatusBits`; retail FUN_062e8270

- **CO-049: Multi-ledge paths of the ledge soup builder are never used.** Both retail callers (the phantom box builder and the default pyramid part) insert one ledge with the default options, so the root hull, weld and several-ledge paths are ported but nothing reaches them. Where: src/IVP/ivp_compact_builder/ivp_surface_builder_ledge_soup.cpp:1412 `BuildRootConvexHull` and the weld / N-ledge paths; callers src/Common/Physics/common_phantom.cpp:170, src/Common/Physics/common_physys.cpp:331

- **XS-014: Goods trade-response path has no user.** In retail, `add_good_item` has no caller in any module, the client never builds or sends a `TradeResponseInfo`, and the server forwards a trade response as controller message 0x3f, which Content does not handle. The port reproduces all of it. The member names of the two structs (`Price`, `OfferedGoods`, `RequestedGoods`) therefore rest on no use. *Effect:* None: the path cannot run. *Fix:* Keep (the functions are exported by retail). A comment on the structs saying that nothing uses them would spare the next reader the search. Where: src/include/common_goodinfo.h:29 `GoodDesc` / `TradeResponseInfo`; retail `add_good_item` at 0630a9d0, `IServerImpl::TradeResponse` at 06d45840

### Part 11: FLServer.exe

- **GA-028: FLServer has an unused info dialog and an unwritten string array.** Retail contains a tree-view info dialog that nothing constructs, with a recursive refresh routine (00407600) that only calls itself, and a routine (0040c8e0) that adds a name to a 64-entry string array and has no caller. The port compiles the dialog but does not port the refresh routine, and keeps the string array (only freed by the destructor) that can never be filled. *Effect:* None; no user can reach the dialog or the array. Where: src/FLServer/ServerInfoDlg.h:9-18 `CServerInfoDlg`; src/FLServer/FLServer.h:95-99 `OwnedStrings` / `OwnedStringCount`; retail .text:00407600 and .text:0040c8e0

### Part 11: alchemy.dll

- **EN-065: Base particle emit routine has no caller.** The only EmitOne that is called is the mesh appearance's own override; the base routine and its helper are not reachable through port code. *Fix:* delete (touches the mesh partition). Where: src/alchemy/alchemy_genericfx.cpp:776 `FGenericFxObjectBase::EmitOne` and src/alchemy/alchemy_common.cpp:584 `EmitOneParticle`

### Part 11: Thorn.dll

- **EN-064: Unused math and transform helpers in Thorn, alchemy and RendComp.** Each has no caller anywhere in the tree (searched by name across `src`). *Fix:* delete. Where: src/Thorn/Thorn.cpp:61 `ThornMath*`, 94 `ThornMatrixToQuat`; src/Thorn/SplinePath.cpp:2267 `ThornQuatMul`, `ThornQuatSlerp`, `ThornQuatToMatrix`; src/Thorn/ThornScene.cpp (anonymous namespace: `ApplyForwardCsys` 784, `PackXform` 393, `UnpackXform` 399, `Lerp3` 1062, `Lerp9` 1544, `CopyQuat4` 1580, `Copy12` 387, `Copy8` 311, `ApplyGeoPose` 2249); src/alchemy/alchemy_common.cpp:647 `TransformDirection`, `TransformPoint`, `GetDrawCameraPosition`, `GetDrawCameraOrientation`; src/alchemy/alchemy_appearances.cpp:296 `CameraSpaceVector`; src/alchemy/alchemy_genericfx.h:418 `GetNodeWorldXform`; src/RendComp/RendComp.cpp:33 `FRendCompXform`, `AsFloat12`

## 12. Build and repository

### Part 12: freelancer.exe

- **CB-042: Client does not compile with widescreen support off.** With `FreelancerWidescreenSupport=0` (and RP9 off) the `#else` branches pass the wrong pointer types. The default configuration (both on) builds. *Effect:* A build with those switches off fails to compile; the retail-style 4:3 build documented in Directory.Build.props cannot be produced. *Fix:* Cast the arguments (`reinterpret_cast<Vector const*>(G_MouseRay)`, pass `Xform` unchanged); risk: none. Where: src/freelancer/Client/Interface/win3d.cpp:1002 and :1049 (`MouseLeave(G_MouseRay)` with `float[3]` where `Vector const*` is expected); src/freelancer/Client/Space/Environment/star_sphere.cpp:2028 (`SetWorld(reinterpret_cast<float const*>(Xform))` where the interface takes `const Transform*`, include/render/IRenderPipeline.h:85)

### Part 12: MemoryDiagnostics (port-only tool)

- **EN-066: Developer-machine paths in the memory diagnostics tool.** Default log and symbol-cache paths point at the original developer's drives. *Effect:* On another machine the tool writes under a missing D: drive or fails to cache symbols until the user sets the paths. *Fix:* default to a folder under the user's temp directory. Where: src/MemoryDiagnostics/diagnostics.cpp:425 (`D:\Temp\FreelancerLeaks`), 195 and 229 (`J:\pdb_cache`)

## 13. Port mistakes already corrected to retail

History, nothing to decide. These edits changed what the port does, each backed by the retail code.

### Part 13: freelancer.exe

- **CA-036: Costume globals once overran separately, now laid out as retail.** The port kept each costume as three separate globals (header, count, tail), so an accessory count above eight overran into whatever the compiler placed next. Phase 2 replaced them with two whole `Costume` structs in retail's order and the same copy loop. *Effect:* History only: the overrun now hits what retail's hits. Where: src/freelancer/Client/Core/player_state.cpp:83-89 `FPlayerCostumes`, `G_PlayerCostumes`

- **CA-037: Activate-app override was a constant instead of the display flag.** A constant-false stand-in was replaced by the read of the display setting `present_when_inactive` (DAT_0067a438), as retail does. *Effect:* None: the byte is only ever cleared at start up, so the result did not change. Where: src/freelancer/Client/Core/window.cpp:145 `OnActivateApp`

- **CB-009: Out-of-cargo-space voice line queued in trade screen.** The port had a stub that only logged "voice queue not ported" where retail enqueues the `insufficient_cargo_space` voice line. Phase 2 replaced it with `NnVoiceEnqueue(G_InsufficientCargoSpaceVoiceId, 0)`. *Effect:* The pilot voice line plays again. Where: src/freelancer/Client/NeuroNet/Economy/nn_trade.cpp:952 and :967 `NnTrade::SetMode`; retail FUN_004c1ae0

- **CB-010: Game camera constructor no longer zeroes bytes retail leaves alone.** The port wrote zero into +0xcc, the clear colour bytes and +0xf7 of the game camera and into the three bytes after +0x1a0 of the first-person camera; retail writes none of them. The ctor now leaves them, so heap-built cameras (HUD comm and target cameras) carry whatever the allocator returned. *Effect:* None: the clear colour is only used when the camera's clear-colour flag is set, which the constructor clears. Where: src/freelancer/Client/Space/Cameras/space_camera_game.cpp:122 `FGameCamera::Construct`; src/freelancer/Client/Space/Cameras/space_camera_first.cpp:110 `FFirstPersonCamera::Construct`; retail FUN_0051b2f0, FUN_00517180

- **CB-011: Asteroid band lighting brought to retail operations.** The port read the particle normal one float too far in the dot product, skipped lights whose sample failed, guarded against null band, zone and particle array and against a zero light vector, and kept NaN in the final clamp. Phase 2 made it read the normal at its real offset, count every light, drop the guards and clamp from above with NaN becoming 1.0. *Effect:* Band particle colours match retail. Where: src/freelancer/Client/Space/Environment/cli_asteroid.cpp:1296 `BandBakeLighting`; retail FUN_0054cfb0

- **CB-012: Asteroid band ring builder brought to retail operations.** The port had null tests that retail lacks, skipped the particle allocation for a count of zero, used the wrong even test for negative differences and computed a y radius retail never reads. All of these were corrected (the retail allocation is now `operator new` with `std::nothrow` unconditionally). *Effect:* Particle counts and positions match retail; the negative-difference case is unreachable with normal data. Where: src/freelancer/Client/Space/Environment/cli_asteroid.cpp:2809 `BandBuildExclusionRings`, :2795 `BandDiffIsEven`; retail FUN_0054c8b0

- **CB-013: Asteroid field exclusion distance squared unrounded as in retail.** The port set the exclusion distance through the exported setter, which rounds to float before squaring. It now uses the inline setter that squares the unrounded double. *Effect:* The exclusion distance can differ in the last float bit from the old port; nothing visible. Where: src/freelancer/Client/Space/Environment/cli_asteroid.cpp:594 `CliAsteroidLoadFieldIni`; retail FUN_00520850 0x005214f3..0x00521509

### Part 13: Common.dll

- **CO-057: Physics step ran at the caller's x87 precision.** The port used to run the step with whatever precision control the caller had. It now saves the control word, ORs in 0x300 (64-bit mantissa), runs the step and restores the word, as retail does with `FSTCW`/`FLDCW`. *Effect:* History only: the client runs at 24 or 53 bits, so before the fix the simulation rounded differently from retail. Where: src/IVP/ivp_physics/ivp_environment.cpp:951 `IVP_Sim_Unit_Manager::simulate_variable_time_step`; retail FUN_06360a40 (06360a46..06360aa0)

- **CO-058: Loadout cargo number test used the wrong atof.** The "is the third value a number" test used the UCRT `atof`; it now uses `MsvcrtAtof`, matching retail's call into MSVCRT.DLL. The two differ for tokens like `0x10`, `inf` and `nan`. *Effect:* History only. Where: src/Common/Archetypes/common_loadout.cpp:145 `Loadout::ReadCargoLine`; retail 06311c30

- **CO-059: Equipment traversal reset its state on an unknown state value.** The default case used to set the walk state to 0 before returning null; retail returns without writing. The port now matches. *Effect:* History only; the state is never outside the written values. Where: src/Common/Equipment/common_cequip.cpp:875 `CEquipManager::Traverse`; :936 `CEquipManager::ReverseTraverse`; retail 0629b463, 0629b540

- **EN-055: Script float token parsed with the MSVCRT atof.** The port used the UCRT atof; it now calls the MSVCRT one as retail does. Different parsing only for hex floats and inf/nan spellings. *Effect:* History. Where: src/Common/Bases/common_thornscript.cpp:56; retail 0627bca0 (0627bcd9)

### Part 13: Content.dll

- **GA-024: Players-in-range comm target kept unordered distances.** The port used to keep a player whose distance compare was unordered (`!(d > 1e8)`); phase 2 changed it to keep only `d <= 1e8`, as retail does. It now does. *Effect:* Only differs for a NaN position. Where: src/Content/RandomMissions/RandomMissionMachine.cpp:1154-1159 `FRmRuntimeMachine::ResolveLine`; retail LAB_06f89e90 kind 8 (06f8a1a0, `test ah,41h; jp 06f8a264`)

### Part 13: Server.dll

- **GA-035: AddEquipment stores the mission flag.** The seventh argument was documented as a no-combine flag and its value never reached the descriptor. Phase 2 stored it in `EquipDesc::bMission` as retail does and renamed the parameter. *Effect:* Items added as mission cargo (loot, pub::Player::AddCargo) keep their mission flag. Where: src/Server/server_playerdb.cpp:2000-2024 `PlayerData::add_equipment` (`Desc.bMission = bMission`); retail 06d4efc0 (06d4eff9, 06d4f0aa)

- **GA-036: pub::SpaceObj getters now match retail's lookups and narrowing.** Phase 2 replaced the plain lookup by the live lookup (FUN_06d00670, rejects a destroyed object), replaced the C++ casts by retail's `ObjectClass` mask test, made a non-CEqObj in EnumerateCargo return -2 and read items straight off the CECargo, and rebuilt GetVoiceID's three results (-2 miss, -3 destroyed, -4 non-CEqObj). Null tests on the archetype in GetSolarArchetypeID and GetGoodID were dropped (see GA-038). *Effect:* A destroyed, not yet removed object returns -2 as in retail; return codes for non-matching classes follow retail. Where: src/Server/Space/server_pubspace.cpp (`GetLocation`, `GetMotion`, `GetRep`, `GetType`, `GetHardpoint`, `GetRadius`, `GetMass`, `GetCenterOfMass`, `GetTarget`, `EnumerateCargo` at :704, `GetVoiceID` at :561 and others); retail each body's call of FUN_06d00670

### Part 13: rpclocal.dll

- **GA-048: Id block copy allocation is now non-throwing.** The id array was allocated with the throwing `operator new`; retail's allocator returns null on failure, so phase 2 switched it to `std::nothrow`. The code now does. *Effect:* Differs only on out-of-memory. Where: src/rpclocal/rpc_containers.cpp:1221 `RpcIdBlockWireCopy`; retail 06d9472e (06db1f8a)

### Part 13: Shading.dll

- **EN-030: Material batcher bin order and index copy corrected.** Three port mistakes were corrected: SetBinOrder inserted and counted where retail memmoves and leaves Count unchanged; Submit cloned `Indices + Count` where retail clones from the index start with the span; StartupFromOuter logged raw strings with doubled backslashes. *Effect:* History only. No effect with shipped keys: bin 0 is -1. Where: src/Shading/MaterialBatcher.cpp:737 `FMaterialBatcher::SetBinOrder`, 872 `Submit`, StartupFromOuter FDUMP paths; retail FUN_06ec9190, LAB_06ec9570

### Part 13: alchemy.dll

- **EN-020: Particle spawn test no longer queries each field.** The port used to QueryInterface and Release each field; phase 2 changed it to borrow the field pointers from the vector as retail does. *Effect:* History only. Where: src/alchemy/alchemy_genericfx.cpp:1098 `FGenericFxObjectBase::TestParticleSpawn`; retail FUN_062445c0

- **EN-027: Appearance slot +0xA8 returned success, retail returns -7.** The base stub returned GR_OK; phase 2 made it return 0xfffffff9 as all eight retail appearances do. Nothing calls it. *Effect:* History only. Where: src/alchemy/alchemy_genericfx.h:288 `FGenericFxObjectBase::Pad42`; retail 062194f0 et al.

- **EN-028: Dust appearance now reports its bounding sphere.** Dust used the base 0xfffffff9 return so an effect's bounds skipped dust nodes; phase 2 ported the real body. *Effect:* History only. Where: src/alchemy/alchemy_appearances.cpp:2977 `FLDustAppearance::GetBoundingSphere`

- **EN-029: Effect archetype and library creation now run Initialize.** The port did not call Initialize on newly created archetypes and libraries; phase 2 added the calls with the retail result handling (non-zero destroys the object). *Effect:* History only; both bodies return 0 on a fresh object. Where: src/alchemy/alchemy_factory.cpp:226 `FComponentFactory::CreateInstance`; retail 06222267, 062225b8

## Appendix: findings that no longer apply

Items from the sweep logs that were checked against the current code and dropped, with the reason.

- phase10/misc Suspected issues: the two Dr. Watson event locals in `ClientCrashFilter` (main.cpp) were named the wrong way round (was CA-043): fixed on 2026-11-28 by swapping the two local names; the compiled code is unchanged.
- phase2/LEFT_OPEN 02_freelancer: "ISound slot 29 `IsFinished` may be the wrong sense": settled. `SourceIsFinished` (Common/Audio/sound_arch.cpp:1256) answers 0 for a looping source and `Update` returns the negation ("still alive"), so the name is correct.
- phase2/LEFT_OPEN 03_freelancer: dead `ApplyScreenQuadRenderStates` / `ScreenQuadSet*State` and the comment naming menu_ui_draw.cpp: the symbols are gone from the tree (grep finds none).
- phase4/client-names Suspected issues: comments naming event id 0x10 "USER_CANCEL": already corrected in phase 4, code always tested 0x10.
- phase5/casts-client Suspected issues: `fncmp.py` printing ALL SAME when `freelancer.exe` is missing: fixed, `.agent-tools/fncmp.py:769-777` now prints "MISSING from ... (build failed?)" and counts it as bad.
- phase6/client-ui Suspected issues: `kPartDrawStage0` comment naming SELECTARG1 / DIFFUSE: comment removed, the current one (Common/Graphics/part_cache.cpp:661) is correct.
- phase7/client-rest Suspected issues: `EnterMenuState` (FUN_005743a0) and `MenuStateDriverUpdate` (FUN_00573eb0) not in the export: still not carved, but settled by disassembly: FUN_005743a0 copies `ecx` to `ebp` (`mov ebp, ecx` at 005743d4) and takes one stack argument, FUN_00573eb0 uses `ecx` as `this` at 00573ebf; thiscall conversions are right.
- phase9/client-neuronet Suspected issues: `nn_group_control.cpp:723` going `void*` -> `IObjRW*` -> `FClientGameobj*`: now `static_cast<FClientGameobj*>(IObjRW*)` through the real inheritance (nn_group_control.cpp:723, nn_help.cpp:328).
- phase9/client-ui Suspected issues: `FThornSound::ResolveVoice` storing `FVoiceMsg*` in an `ISound*` member: now an implicit conversion through the class hierarchy (`FVoiceMsg : IVoiceMsg`, gf_thorn_sound.cpp:209-210), no cast.
- phase5/casts-client Suspected issues: concurrent edit of ivp_math.h breaking the link: one-off, repaired.
- phase2/RETAIL_QUIRKS 05 `nn_load_save` Resume / `nn_prompt` Yes-No teardown: comments were corrected in phase 2 and the code is the retail call; nothing odd remains.
- phase2/RETAIL_QUIRKS 05 `nn_tooltip.h` size 0x16c: the header now says 0x170 (nn_tooltip.h:9, nn_tooltip.cpp:570).
- phase2/BEHAVIOUR_CHANGES 07 `BandBuildExclusionRings` `(void)RadiusY` (and phase2/RETAIL_QUIRKS 07 "retail computes RadiusY"): the y radius is no longer computed in the port (no `RadiusY` in cli_asteroid.cpp).
- phase6/client-space `kRsAsteroidCull` comment "CULLMODE (0x8d)": the comment at cli_asteroid.cpp:2228 now says COLORVERTEX.
- phase6/integrate `PosSelectionType` names swapped and `ZoneShape` numbering: corrected (server_cobject.h:230, server_pub.h:114; Content uses `POS_SEL_XZ_PLANE`, `ZONE_SHAPE_BOX`).
- phase6/integrate `INotify::Event 0x11` for trade lane rings: the client now uses `ShieldOfflineStateChanged` (client_gameobj.cpp:2440, client_equip_fx.cpp:997).
- phase9/client-space `FNebulaEffect::Update` reading camera `FlagBC` by index: nebula.cpp:2679 now uses `Camera->FlagBC` (a request, carried out).
- phase9/client-space `FEffectArch::SndEffect` compared with a pointer: not an issue as stated (SndEffect is a typed sound pointer); the real item is the effect list filter, kept as CB-043.
- phase10/integrate `InsideSoundCone` as `int`: the declaration is `unsigned` now (client_cliobj.h:606).
- phase10/integrate removed `ShipCameraParamsClear`: no such symbol remains in the tree.
- phase10/integrate `SendServerDestroyObject` (item 4, "consistent with retail"): confirmation only; the Server writes the whole dword and the rpclocal delivery zero-extends the byte, as the client's whole-dword read expects.
- phase2/LEFT_OPEN 08 `FControllerFloatFn` unused typedef in cli_asteroid.cpp: no longer in the tree.
- phase2/LEFT_OPEN 06 companion raw offsets (`Comp[0x54..0x56]` and others): done by the structs work; the typed classes moved to client_cliobj.h (recent commits); remaining raw reads are naming debt and skipped.
- phase7/client-space Null tests dropped, `ShipPreprocessEquipUpdate` kept `if (this == nullptr)`: retail tests ECX there, so the port matches; no entry.
- CruiseBehavior ctor "port zeroes CachedHandle08" (phase2/RETAIL_QUIRKS 09_Common): the claim was wrong and withdrawn in phase 2; Behavior's constructor zeroes the field in retail and port alike.
- PathfindManager::SetCruiseLock misleading name (phase2/LEFT_OPEN 09_Common): `SetCruiseLock` no longer exists in `src/`.
- `LaunchAction` member `LaunchType` passed as the dock port index (phase2/LEFT_OPEN 09_Common): the member is now `DockPortIndex` (common_launchaction.cpp:62, constructor parameter `InDockPortIndex`).
- `common_roomdata.cpp:151` calls the CRT `atof` (phase2/LEFT_OPEN 10_Common): the code now calls `MsvcrtAtof` (common_roomdata.cpp:151).
- `ElemVectorSize` has no caller (phase10/common Suspected issues): `ElemVectorSize` is now called at common_aitargetlist.cpp:373.
- Old TERMINAL_TYPE enumerators did not match the stored values (phase4/shared-names Suspected issues): replaced by `TERM_*` with a comment on the values, no code behaviour.
- IVP naming proposals `freeze_check_dtime`, `short_term_mem` / `sim_unit_mem`, `controller_phantom` for `first_child`, `extra_radius` for `field_94` (phase2/LEFT_OPEN 18_IVP): all four were applied (ivp_environment.cpp `freeze_check_dtime`, `short_term_mem`; ivp_real_object.h:525 `controller_phantom`; `extra_radius` in ivp_real_object.cpp).
- Energy-budget names for `IVP_ListManager_CorePairEntry::_field24` and environment `+0x120` (phase2/LEFT_OPEN 18_IVP): the old member names no longer appear in `src/IVP`.
- phase7/common "Null tests dropped": the log says none.
- phase5/ivp Suspected issues: "None new"; the double free it points at is entry CO-055.
- FControllerNode HeartbeatAccum / HeartbeatTimer swapped against retail (phase2/LEFT_OPEN 20_Server): the struct in src/Server/server_dlls.cpp:98 now has `HeartbeatPeriod` +0x10 and `HeartbeatAccum` +0x14 in retail's order.
- Ship_QueueDying / GDyingShips named for ships that left through a dock (phase2/LEFT_OPEN 20_Server): renamed `GDockExitedShips` / `Ship_QueueDockExited`.
- GDockExitedShips comment says the list is ship.cpp's file-static (phase4/server-split): the list now lives in server_serverspace.cpp:106 and the header comment describes it.
- PosSelectionType names 1 / 2 swapped (phase6/server): `POS_SEL_YZ_PLANE = 1`, `POS_SEL_XZ_PLANE = 2` now and `GetEmptyPos` uses the names.
- server_pub.cpp ten `g_pClientInterface` tests not checked (phase2/LEFT_OPEN 20_Server): no test remains in server_pub.cpp; covered by GA-037.
- Fate values disagree "between files" (phase6/server): kept as GA-034.
- NnPath terminal type 2 listed as a berth in DockQueues.h (phase4/content-names): `TERM_PAD = 2` is now named in common_iface.h:149 with the note that the archetype table maps "pad" to 6.
- Gcs.h FGcsDockConversation::Response comment vs DOCK_HOST_RESPONSE (phase6/content): comment now reads "0 hostile, 2 denied, 3 stand by, 4 granted", consistent with the enum.
- `FPacketBase::PayloadDwords()` unused (phase9/net): no such member in the tree any more.
- FPacketBase pointer-typed `MarshalPtr` and typed `Allocate` experiments (phase9/net): tool notes about compiled code, no oddity left in source.
- RpcDispatchMsgs "spins forever" (phase2 22_net): the log itself says the finding was wrong; the real behaviour is GA-039.
- RemoteClient `Header & 0xff` / RemoteServer `PacketId & 0xff` versus 0xfff opcode mask (phase6/net): no opcode is above 0xff, nothing differs.
- RpcRelationListPushBack comment names 06d8cad0 for the whole function (phase7/rpc): the comment at rpc_containers.cpp:578 now cites 06d88e81 for the push-back and FUN_06d8cad0 on `FRpcRelationList::Link`.
- SpacePop `new (std::nothrow)` vs retail plain new (phase2/LEFT_OPEN 13_Content): the log says the port matches (VC6 new returns null).
- AccountsDlg message-map comments (phase2/RETAIL_QUIRKS 20_Server): comments were right and are clarified; no oddity.
- phase6/ivp-engine: SoundManager play pass "LocFlags (2) lands in the notify bit": `DSBPLAY_LOCSOFTWARE` is 0x4 in dsound.h and equals `kInstanceSoftware` (0x4), so the retry sets the software bit; the note's value was wrong.
- phase6/materials: Colorize `GetParameterAddress` comments "Diffuse/Ambient slot": the comments are gone (current code at MaterialImpl.cpp:3507 is consistent).
- phase6/materials: `FMaterialMapRule::Key` default 1 versus `RemapType` skipping other keys: harmless and checked, nothing to decide.
- phase6/render: `RemoveFaceGroupChannels` / loader masks 0xFFFFF1FF / 0xFFFFF2FF "do not clear the whole texture count": each result is OR'ed with exactly TEX1 / TEX2, so the count ends up correct for counts up to three.
- phase6/render: `GetPipelineState` accepts Id <= 0xE: the extra id maps to the ability dwords (RP9.cpp:2434) and the comment explains it; consistent.
- phase5/engine-iface: `FDirectX9::GetModelview` never writes its out parameter: it now copies the result with `memcpy` (RP9.cpp:4152).
- phase5/headers: `FThornEntity` memset over non-trivial members: the members after `Snap` (ThornScene.h:194..) are pointers, floats and ints; the string and set members come before it.
- phase5/engine-iface and phase9/render: `void*` stub parameters in EngBase for instance indices: harmless typing, no behaviour.
- phase9/materials: `FNomadContext` / texture-query struct duplicates: restructuring only.
- phase2/RETAIL_QUIRKS 27_engine "sweep said the listener never moves" (MixerTick pose): a comment correction already made; nothing to decide.
- phase2/LEFT_OPEN 27_engine: `FAleChunk::DeleteNode` named wrongly: the function is now `CreateNode` (alchemy_types.h:657).
- phase2/LEFT_OPEN 26_render: `FMaterialImpl::Exclusion68_` never read: no such member exists any more.
- phase2/LEFT_OPEN 99_followup: `IServer::MissionResponse` parameter names: now `OfferId` / `OfferKind` (rpc_iserver.h:107).
- phase2/RETAIL_QUIRKS 25_render: `ComposeAppearanceWorldTransform`, FLBeamAppearance update, RendComp VMeshPart indices, DrawShadow/SubmitWireGeometry states: plain confirmations without a deviation; the code agrees.
- phase2/RETAIL_QUIRKS 27_engine: SoundManager `Pad108` / `PadC0`, FUtfHeader, MEM table: comments only.
- phase7/engine: `FDeformPart::Reset` "releases Lod twice": the second release is balanced by the extra AddRef at bind (comment at DeformablePart.cpp:62); the null test is entry EN-013.
