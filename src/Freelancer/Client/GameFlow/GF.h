// GF: the client state for being docked at a base, and the Support-file functions it runs.
//
// Retail: freelancer.exe, Client\gf\Gameflow.cpp and Client\supt\Support.cpp.

#pragma once

// The state object is a CGF (GF.cpp), an IEnvironment with three bytes: "first frame pending"
// (Init sets it, the first Update clears it), "base entered" and the Init argument. The main
// loop's state machine (ClientState.cpp) enters it for CLIENT_STATE_BASE and for
// CLIENT_STATE_LOAD_GAME on a base, calls Slot10 for CLIENT_STATE_DOCKED, and Destroy and Update
// like every state; InitializeEngine calls PreInit and the atexit teardown Shutdown.
//
// Its methods call into the Support file: entering and leaving a base, the base frame and its
// tick, and the mouse tracking over room hotspots (Hotspot.h).

#include "Core/IEnvironment.h"

class CHotspot;

// The GF state object (methods in GF.cpp).
IEnvironment* GetGameflowState();

// The LocationController maps, the CharacterInfoDB database and its preload scripts.
void InitGameflowData();

// CharacterInfoDB, the location maps, the room object list and the engine-instance cache
// emptied; returns the hotspot leak check's answer (ReportLeakedHotspots).
bool ShutdownGameflow();

// The engine-instance table: 256 engine handles (-1 = none), 256 material-cache entries and a
// count. Each of the Count entries has its material slot released and its handle given back
// (ReleaseHandle), then every slot is reset to -1 / null and Count to 0. Nothing in
// freelancer.exe ever adds an entry, so in practice this only rewrites the initial state.
// Callers: the space exit, ShutdownGameflow, LeaveGameflowBase.
void ResetEngineInstanceCache();

// Enters a base. locationID 0 goes through EnterClientLocationBase (the base's own start
// location); otherwise SetClientLocationBase, ApplyClientLocationAudio and
// ChangeClientLocation on it. fromIntro is CGF's m_FromIntro: when clear the arrival caption is
// shown. Returns true.
bool EnterGameflowBase(unsigned baseID, unsigned locationID, bool fromIntro);

// Cuts to black (SetFadeImmediate(1.0)) and makes the base frame answer
// CLIENT_STATE_MISSION_BRIEFING. Callers include the script sequence's stop.
void RequestGameflowMissionBriefing();

// Leave the base (CGF::Destroy).
void LeaveGameflowBase();

// Holds until frame count + 2: the base frame passes a zero frame time until the frame counter
// has moved past it. Callers: RoomControl and the script sequence.
void HoldGameflowTime();

// The arrival caption's delay in milliseconds. The GameFlow script sequence's AddScript stores
// each added script's duration there.
void SetGameflowArrivalDelayMs(unsigned delayMs);

// Make the next base frame answer CLIENT_STATE_LAUNCHING (once).
void RequestGameflowStateFive();

// Stores baseID for the MissionBriefing state, whose update reads it through
// GetGameflowLocationBase. Callers: EnterGameflowBase and the location change.
void SetGameflowLocationBase(unsigned baseID);
// The MissionBriefing state's read of the stored base (MissionBriefing.cpp).
unsigned GetGameflowLocationBase();

// The MissionBriefing state keeps two bytes the nav map reads and writes through the accessors
// below: g_MissionBriefingNavMapUp is 1 while the state's Update builds the CNNNavMap,
// g_MissionBriefingContinue is the "continue" request. The state itself is MissionBriefing.cpp;
// these members of it are globals here, next to their accessors.
extern unsigned char g_MissionBriefingNavMapUp;
extern unsigned char g_MissionBriefingContinue;
// Caller: CNNNavMap::Create.
unsigned char IsMissionBriefingNavMapUp();
// Sets g_MissionBriefingContinue. Caller: CNNNavMap::OnEvent.
void RequestMissionBriefingContinue();

// With a room camera: forgets the letterbox camera and resets the room camera's letterbox
// (CRoomCamera::UpdateLetterbox(camera, 0)). Callers: CGF::Resize, NN_Preferences.
void ResetGameflowRoomLetterbox();

// The hotspot tracking reset: tracking off, no hovered hotspot, input unlocked.
void ResetHotspotTracking();
// The hovered hotspot forgotten, no leave event. Caller: RoomControl.
void ClearHoveredHotspot();
// The same, only when hotspot is the hovered one. Caller: the CHotspot destructor.
void ClearHoveredHotspotIf(CHotspot* hotspot);
// Stop tracking: the hovered hotspot (if any) gets a leave with point {0, 0}.
void ReleaseHoveredHotspot();
// Set / clear the input lock: while it is set the tracking ignores the mouse. Callers: the
// script sequence's setup / stop and RoomControl.
void LockHotspotInput();
void UnlockHotspotInput();
