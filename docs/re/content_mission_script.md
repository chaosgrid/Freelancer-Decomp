# Story mission machine (`[Trigger]`, `Cnd_*`, `Act_*`)

The story missions of the campaign (`Mission_01a` … `Mission_13`, `GenericMission`) are INI scripts, `DATA\MISSIONS\M01A\m01a.ini` … `M13\m13.ini`. One trigger engine runs all of them.

This page describes the script format and the structure of the engine (TU21 and TU38 in [content.md](content.md)). The arguments of each opcode are in [missions-conditions.md](../ini/missions-conditions.md) and [missions-actions.md](../ini/missions-actions.md).

Code: `src/Game/Content/Missions/MissionScript.*`, `MissionCnd.*`, `MissionAct.*`, `MissionNag.*`, `MissionObject.*`, `MissionObjectLoad.cpp`, `MissionObjectSpawn.cpp`, `MissionPlayer.cpp`, `MissionNNPath.*`, `MissionObjective.*`, `MissionObjectSave.cpp`, `MissionDialogs.*` and `src/Game/Content/Bases/RTCScripts.*`.

## Mission controller

The mission class is a descendant of `IDLL` with a 31-slot table:

- Slot 0 receives a controller message. If the completion flags are set, it calls `pub::Controller::Destroy`.
- Slot 1 is the destructor.
- Slots 2–6 look up and create mission objects by label or id.
- Slot 18 binds the player.
- Slot 21 is the mission message dispatcher (heartbeat, save `4`, load `5`, `0x1000` for the activation of the initial triggers, player events).
- Slot 25 parses the INI. Slot 26 parses the `State` token.
- Slots 23 and 24 are the success and failure messages (`pub::Player::DisplayMissionMessage`).
- Slot 28 broadcasts `0x100F` (`NpcSystemEnterMessage`) to the triggers.
- Slot 30 tracks the mission state and calls back into `Story`.

The descendants (`Mission_*`) differ in the destructor. For `01a` and `01b` they also differ in the message handler of slot 21. Each constructor opens its own INI (`Missions\M0N\m0N.ini`; for `GenericMission` the path comes from `CreateParms`) through `pub::GetDataPath` and `INI_Reader`, and calls the parser.

`DestroyMission` (a random mission) shares only the base controller with the story missions (slot 0, the object maps). It has no triggers. It has a `StateMachineGroup` and a generator.

## INI parsing

The sections of `m0N.ini` are processed in this order:

1. World object sections (in the `MissionObject` base): `[MsnLoot]`, `[MsnSolar]`, `[MsnShip]`, `[MsnFormation]`, `[MsnRandEnc]`, `[Mission]` (`mission_title`, `mission_offer`, `reward`, `npc_ship_file`), `[ObjList]`, `[MetaBehavior]`, `[NNObjective]`, `[Dialog]`.
2. `[Trigger]`: the triggers.
3. `[NPC]`: the named NPCs of the mission.
4. `[Dialog]`: dialogue lines (`line = …`; the speaker `Player` is the player).

Loading a save (message 5) also reads `[MissionState]` (`rtc`, `ambi_scene`), `[TriggerSave]`, `[NNObjective]` and `[BStoryMissionDone]`.

### The `[Trigger]` section

```
[Trigger]
nickname = general_triggers
system   = Li01
Cnd_True = no_params
Act_ActTrig = king_dies
Act_NagDistLeaving = std, escort, escort, 21970, 4000, NAG_IN_COMBAT

[Trigger]
nickname = king_dies
system   = Li01
Cnd_Destroyed = escort, 1, EXPLODE
Act_ChangeState = FAIL, 21960
```

- There is no `cond` key. The condition is a `Cnd_*` key (one per trigger). The actions are `Act_*` keys (any number, executed in the order written). The other keys are `nickname` (id = `CreateID`), `system`, `repeatable` and `InitState`. Key names are compared case-insensitively (`Act_Ethercomm` is the same as `Act_EtherComm`). Unknown keys are skipped without a message.
- Triggers are kept in a map by id. The active ones are in a list. The trigger states are `ACTIVE`, `INACTIVE` (the default) and `COMPLETE`. Message `0x1000` activates the triggers with `InitState = ACTIVE`. `Act_ActTrig` and `Act_DeactTrig` enable and disable a trigger by nickname. `Cnd_WatchTrigger` waits for another trigger.
- A condition subscribes to a set of dispatcher message ids. For example, `Cnd_Destroyed` subscribes to the destruction of an object. When `Matches` is true, the `Act_*` list is executed. The key `repeatable` sets whether the trigger repeats. Deferred actions (`Act_ActTrig` with a delay, `Cnd_Timer`) tick on message `0x20`.
- The `State` value of `Act_ChangeState` is the token `FAIL`, `SUCCEED` or `NO_STATE` (the numbers 0, 1 and 2; anything else is `-1`). It sets the desired state of the mission (`MissionState`, written to saves as `MissionStateNum`). Slot 30 shows the success or failure message according to the value, and reports the completion code to `Story`.
- There are 44 `Cnd_*` and 85 `Act_*` opcodes. Each is a separate class (`Missions/MissionCnd.*`, `Missions/MissionAct.*`, `Missions/MissionNag.*`) with string parsing (`Parse`) and execution.

## Chapter numbers

`MissionNum` is a `Story` field (0…42). The mission constructor writes two numbers: the current number, and the "completion code" that `Story` receives on success.

| Mission | Number | Code | Mission | Number | Code |
|---|---:|---:|---|---:|---:|
| `Mission_01a` | 1 | 2 | `Mission_07` | 22 | 23 |
| `Mission_01b` | 4 | 4 | `Mission_08` | 25 | 26 |
| `Mission_02` | 7 | 8 | `Mission_09` | 28 | 29 |
| `Mission_03` | 10 | 11 | `Mission_10` | 31 | 32 |
| `Mission_04` | 13 | 14 | `Mission_11` | 34 | 35 |
| `Mission_05` | 16 | 17 | `Mission_12` | 37 | 38 |
| `Mission_06` | 19 | 20 | `Mission_13` | 40 | 41 |

The `Story` message handler picks the continuation by the completion code:

- Code 2 (`01a`): chapters 3 and 4, and an immediate launch of `Mission_01b`.
- Code 4 (`01b`): "wait for money" (chapter 5).
- Codes 8, 11, 14, 17 and 26: the next number (9, 12, 15, 18 and 27), waiting for money.
- Codes 20, 29, 32, 35 and 38: the next chapter and an immediate launch of `Mission_07`, `10`, `11`, `12` and `13`.
- Code 23: chapter 24 (wait).
- Code 41: chapter 42 (the campaign is over).

"Money" is the `delta_worth` threshold from a table indexed by the number. The indices 5, 9, 12, 15, 18, 24 and 27 hold 3500, 5200, 7000, 10000, 16000, 36000 and 30000. The indices 21, 30, 33, 36, 39 and 42 hold 0. The `Story` heartbeat launches `Mission_02` … `Mission_13` from the "money" numbers 5, 9, 12, 15, 18, 21, 24, 27, 30, 33, 36 and 39 (see [content.md](content.md)).

Within a single mission, the script "stages" are trigger nicknames and `MissionState`. They are not `MissionNum` values.
