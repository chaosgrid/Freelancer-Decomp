// The LocationController: the base / room registry, its mirror property caches and the base and
// location changes (enter, leave, load, unload) every client state goes through. A singleton.
//
// Retail: freelancer.exe, Client\Gf\LocationController.cpp.

#pragma once

class RoomData;
class BaseData;
struct ICamera;
struct CRoomRuntime;

// The base / room registry, built once after DataConfig through the menu pre-init chain
// (CGF::PreInit -> InitGameflowData).
void BuildClientLocationMaps();
void ClearClientLocationMaps();
// The RoomData of locationID. Null when the id is unknown.
RoomData* LookupClientLocationRoom(unsigned locationID);
// The BaseData of baseID; an unknown id writes an error to the debug log and reads through
// null, as in the original.
BaseData* LookupClientLocationBase(unsigned baseID);

// LocationController field accessors (GetClientLocationBaseMarket and
// GetClientCurrentLocationBaseData are declared in BaseMarket.h). Runtime / state pointers are
// opaque (FLocationBaseRuntime / FLocationRoomState are file-local types); they are null until
// the base / room is loaded.
void* GetClientLocationBaseRuntime(unsigned baseID);
// The base runtime's MissionVendorProperties cache (MirrorPropertyBucket.h), which
// NN_MissionVendor walks.
template <class T> struct MirrorPropertyBucket;
class MissionVendorProperties;
MirrorPropertyBucket<MissionVendorProperties>* GetClientLocationBaseMissionOffers(unsigned baseID);
// The base runtime's NewsBroadcastProperties cache, which NN_News walks.
class NewsBroadcastProperties;
MirrorPropertyBucket<NewsBroadcastProperties>* GetClientLocationBaseNews(unsigned baseID);
void SetClientLocationBaseStartLocation(unsigned baseID, unsigned locationID);
void UpsertClientLocationBaseMissionOffer(MissionVendorProperties const& offer);
void EraseClientLocationBaseMissionOffer(unsigned baseID, unsigned long key);
void UpsertClientLocationBaseNews(NewsBroadcastProperties const& news);
void EraseClientLocationBaseNews(unsigned baseID, unsigned long key);
void SetClientLocationBaseMissionListComplete(unsigned baseID);
void SetClientLocationBaseNewsListComplete(unsigned baseID);
void* GetClientLocationRoomState(unsigned locationID);
// The room state's MirrorDatabase buckets (allocated at room entry). Callers: the IClient
// handlers (IClientImpl.cpp).
class CharacterProperties;
class ScriptBehavior;
class AmbientScriptProperties;
void UpsertClientLocationRoomCharacter(CharacterProperties const& character);
void SetClientLocationRoomCharactersComplete(unsigned locationID);
void UpsertClientLocationRoomScriptBehavior(ScriptBehavior const& behavior);
void EraseClientLocationRoomScriptBehavior(unsigned locationID, unsigned long key);
void SetClientLocationRoomScriptBehaviorsComplete(unsigned locationID);
void UpsertClientLocationRoomAmbientScript(AmbientScriptProperties const& script);
void EraseClientLocationRoomAmbientScript(unsigned locationID, unsigned long key);
void SetClientLocationRoomAmbientScriptsComplete(unsigned locationID);
// The room state's character and script behaviour buckets. Caller: RoomControl.
MirrorPropertyBucket<CharacterProperties>* GetClientLocationRoomCharacters(unsigned locationID);
MirrorPropertyBucket<ScriptBehavior>* GetClientLocationRoomScriptBehaviors(unsigned locationID);
// The room state's ambient script bucket. Caller: RoomControl.
MirrorPropertyBucket<AmbientScriptProperties>* GetClientLocationRoomAmbientScripts(
    unsigned locationID);
// Whether the location's RoomData is loaded (RoomData::Loaded). Caller: the GameFlow script
// sequence's stop.
bool IsClientLocationRoomLoaded(unsigned locationID);
CRoomRuntime* GetClientCurrentLocationRuntime();
void UnloadClientLocationRoomState(unsigned locationID);

// LocationController base and location changes. Every IServer notification (BaseEnter /
// BaseExit / LocationEnter / LocationExit / *InfoRequest) goes to the local server with the
// player's connection id when both the server exists and the no-notify flag is clear.
// CIntroFocus sets the flag before entering an intro base, then clears it when leaving that
// base.
void SetClientLocationNoServerNotify(bool disabled);
//
// The current base, location and their records, the queued change and the transition flag
// zeroed.
void ResetClientLocationController();
// Counts a queued change's timer up; once it reaches the delay, changes to the queued location
// (ChangeClientLocation), runs its audio when asked and clears the queue. Caller: the GameFlow
// tick.
void TickClientLocationController(float deltaSeconds);
// Queue a location change after delay seconds.
void QueueClientLocationChange(unsigned location, float delay, bool withAudio);
// Enters baseID: BaseEnter, loads it at a zero count, count + 1, then its start location (the
// server's, else BaseData's) through ApplyClientLocationAudio and ChangeClientLocation. Caller:
// EnterGameflowBase (no location given).
void EnterClientLocationBase(unsigned baseID);
// The base half of EnterClientLocationBase alone. Caller: EnterGameflowBase (a location given).
void SetClientLocationBase(unsigned baseID);
// Moves to location: across bases (leave the room, unload / exit the old base, enter / load the
// new one, SetPlayerBaseID / SetPlayerLocationID / SetGameflowLocationBase) or within one (leave
// the room), then the new location's records, LocationEnter and the room loaded at a zero
// count, count + 1. The transition flag is set for the length of the call.
void ChangeClientLocation(unsigned location);
// The location's music and ambience and the GameFlow audio fade. Callers outside the
// controller: EnterGameflowBase (a location given).
void ApplyClientLocationAudio(unsigned locationID);
// The next ApplyClientLocationAudio keeps a non-looping music / ambience, then clears the flag.
// Caller: EnterGameflowBase.
void SetClientLocationKeepAudio();
// Leaves the current location and base (LocationExit / BaseExit, rooms and base unloaded when
// their counts reach 0). Callers: LeaveGameflowBase and the menu driver.
void LeaveClientLocationBase();
// Draws the current location through its room runtime. Caller: the base frame.
void DrawClientLocation();
unsigned GetClientLocationCurrentBase();
// The loaded base's solar object id (set by the base load). Callers: the NavBar's dealer tabs
// (NavBar.cpp).
unsigned GetClientLocationBaseSolarID();
// The strid_name of the base the player is in: the current base looked up (an error to the
// debug log on a miss), its BaseData's id through Universe::GetBase, then the IBase's
// StridName. 0 when the entry has no BaseData or the universe has no such base. Callers:
// NN_ArrivalText, the dealer.
int GetClientCurrentBaseStridName();
unsigned GetClientLocationCurrentRoom();
// Cleared by ResetClientLocationController, raised for the length of ChangeClientLocation and
// set by EnterGameflowBase right after its reset. Readers outside the controller include
// NN_MainButton and NN_Pause.
bool IsClientLocationInTransition();
// Sets the transition flag. Caller: EnterGameflowBase.
void SetClientLocationInTransition();

// The current room's camera, or null when no room is entered. The object answers position and
// orientation, which is all the sound mixer asks of it.
ICamera* GetClientRoomCamera();
