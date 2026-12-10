// The script mission (CMissionScript) and its trigger engine: a mission driven by the
// [Trigger] sections of its ini (conditions and actions).
//
// CMissionScript is built over the mission object (MissionObject.h). GenericMission and
// Mission_01a..13 (StoryMissions.cpp) derive from it; the conditions are in MissionCnd.h and
// the actions in MissionAct.h and MissionNag.h.
//
// Retail: Content.dll.

#pragma once

#include "Content/Content.h"
#include "MissionObject.h"
#include "Common/Reputation.h"
#include "X86Math/X86Math.h"

#include <cstdio>
#include <list>
#include <map>
#include <vector>

class CCnd;
class CAct;
class CMissionNag;
class INIReader;
struct CMissionScript;

// The "scan_clamp" flag: cleared by EndMission, set by the offer acceptance, loaded by
// LoadMissionState, saved by SaveMissionState, read by the guides.
extern unsigned char g_MissionScanClamp;

int const TRIGGER_STATE_ACTIVE = 0;   // "ACTIVE"
int const TRIGGER_STATE_INACTIVE = 1; // "INACTIVE"; the default
int const TRIGGER_STATE_COMPLETE = 2; // "COMPLETE"

// Mission states (m_PreviousMissionState / m_MissionState; MissionStateFromName names them).
int const MISSION_STATE_FAIL = 0;
int const MISSION_STATE_SUCCEED = 1;
int const MISSION_STATE_NO_STATE = 2;

// One [Trigger] section: the value of CMissionScript's trigger map, built on the stack by
// LoadTriggerSection, filled by Load and copied into the map. The copy shares the Condition
// and Actions pointers; DeleteContents deletes them.
struct Trigger
{
    int State;                 // default INACTIVE
    CCnd* Condition;
    std::list<CAct*> Actions;
    CMissionScript* Mission;
    std::vector<pub::Controller::Message> EventIDs; // message ids the condition listens to
    unsigned char Repeatable; // "repeatable"
    unsigned int ID;           // CreateID(nickname)

    // Reads the rest of the [Trigger] section into the trigger (Cnd_* / Act_* objects,
    // InitState, repeatable).
    void Load(INIReader* reader);

    // State = ACTIVE, then Condition->OnActivate() when set.
    void Rearm();

    // Deletes Condition and every action.
    void DeleteContents();
};

typedef std::map<unsigned int, Trigger> TriggerMap;

// One entry of the mission's delayed-action list, pushed by delayed actions (e.g.
// Act_StartDialog) and run by TickTimers.
struct MissionTimer
{
    float Remaining;
    CAct* Action;
};

// The object StartRTCScript creates for a started RTC script (RTCScripts.h).
struct CharacterEncounter;

// One RTC script of the mission's m_RTCScripts list: its path, the bar scene handle, the
// started script and two flags. Mission_01b builds one on the stack and copies it in.
struct MissionRTC
{
    FixedString<0x80> Path;
    int BarSceneHandle;                // bar scene of the RTC location slot (-1 none)
    CharacterEncounter* Encounter;    // the started script
    unsigned char Finished;
    unsigned char Repeatable;         // saved as "rtc = %s, true/false"

    MissionRTC()
        : BarSceneHandle(-1)
        , Encounter(nullptr)
        , Finished(0)
        , Repeatable(0)
    {
        Path.Clear();
    }
};

// One ambient scene of the mission's AmbientScenes list: the ambient script path, the pub::GF
// ambient script handle (-1 none), the room and the base. Created by Act_AddAmbient, started
// on base enter (OnBaseEnter), stopped on base exit (OnBaseExit), saved as
// "ambi_scene = %s, %u, %u" (SaveMissionState).
struct MissionAmbientScene
{
    FixedString<0x80> Path;
    int Handle;
    unsigned int RoomID;
    unsigned int BaseID;
};

// The script mission (see the file comment).
struct CMissionScript : CMissionObject
{
    CMissionScript(unsigned int const* inControllerID, CStoryMissionCreateParms const* parms);
    ~CMissionScript() override;

    // The CMissionObject objective timer only while the NN path is idle.
    void UpdateObjectiveTimer(pub::Controller::Message messageID, void const* messageParms) override;
    // The script mission's message dispatcher (calls the CMissionObject body directly).
    void HandleMissionMessage(pub::Controller::Message messageID, void const* messageParms) override;
    // Tears the script down, then runs the CMissionObject body.
    void EndMission() override;
    // SUCCEED display; Mission_13 overrides it.
    void OnMissionSucceed() override;
    // FAIL display.
    void OnMissionFail() override;
    // The CMissionObject body, then [Trigger] / [NPC] / [Dialog].
    void LoadMission(INIReader* reader) override;
    // "FAIL" -> 0, "SUCCEED" -> 1, "NO_STATE" -> 2, else -1 (stricmp).
    int MissionStateFromName(char const* name) override;
    // NPC_SYSTEM_ENTER with the argument as the parms.
    void OnNpcSystemEnter(void const* parms) override;
    // Unless m_IgnoreFail is 1 and state is FAIL: m_MissionState = state,
    // m_StateMessageID = madLibID.
    virtual void SetDesiredMissionState(int state, unsigned int madLibID);
    // Applies m_MissionState when it differs from m_PreviousMissionState.
    virtual void ApplyDesiredMissionState();

    // The per-mission ctor stores (m_StartChapter, m_JoinedChapter, m_TitleStringID,
    // m_JoinSaveStringID).
    void SetChapter(int startChapter, int joinedChapter, unsigned int titleStringID,
                    unsigned int joinSaveStringID);
    // The tail of every mission ctor: OpenContentDataINI (the result is not tested), then
    // LoadMission.
    void LoadMissionINI(char const* iniPath);

    // BASE_ENTER: base enter.
    void OnBaseEnter(pub::Controller::BaseMessage const* baseEnter);
    // BASE_EXIT: base exit.
    void OnBaseExit(pub::Controller::BaseMessage const* baseExit);
    // GF_OBJ_SELECT: character selected in a bar.
    void OnCharacterSelect(pub::Controller::BarCharacterSelectMessage const* select);
    // LOCATION_EXIT: location exit.
    void OnLocationExit(pub::Controller::LocationMessage const* location);
    // MISSION_RESPONSE: the player's answer to the offer.
    void OnOfferResponse(pub::Controller::MissionResponseMessage const* response);
    // SPACE_ENTER: space enter (dialog costume hints).
    void OnSpaceEnter(pub::Controller::SpaceEnterMessage const* spaceEnter);
    // OBJECT_DESTROYED: object destroyed.
    void OnObjectDestroyed(ObjectDestroyedMessage const* destroyed);
    // SYSTEM_ENTER: system enter.
    void OnSystemEnter(pub::Controller::SystemEnterMessage const* systemEnter);
    // SYSTEM_ENTER: the reputation offer pop-up.
    void OnSystemEnterPopUp(pub::Controller::SystemEnterMessage const* systemEnter);
    // ABORT_MISSION: the player aborts the live mission (state message shown, PendingDestroy
    // set).
    void OnAbortMission(pub::Controller::AbortMissionMessage const* abort);
    // DAMAGE_REPUTATION: the player's ship provoked a victim; the mission fails unless the
    // victim was hostile or carries a friendly-fire-off label.
    void CheckFriendlyFire(pub::Controller::DamageReputationMessage const* reputation);
    // PLAYER_MISSION_CHANGED: restart an unfinished RTC script, resend the first objective.
    void OnPlayerMissionChanged(pub::Controller::PlayerMissionChangedMessage const* changed);
    // The [MissionState] body of the save (PLAYER_SAVE).
    void SaveMissionState(FILE* file);
    // The save load (PLAYER_LOAD).
    void LoadMissionState(INIReader* reader);
    // Submits the NPC's job personality (mode 0 / 1).
    static void SubmitNpcPersonality(CContentNpcShip* npc, int mode);
    // Stop and free every started RTC script, then empty m_RTCScripts (destructor,
    // EndMission).
    void ReleaseRTCScripts();
    // Load rtc->Path as an RTC script; when the player is docked at the script's base, start
    // its bar scene (rtc->BarSceneHandle) and keep it in rtc->Encounter, otherwise free it.
    // Act_AddRTC, Mission_01b, OnBaseEnter, OnPlayerMissionChanged.
    void StartRTCScript(MissionRTC* rtc);
    // Undo Act_StaticCam -- m_CutsceneActive = 0, the player ship vulnerable
    // again, m_NagClamp = 0, every NPC's comms unmuted, the ship handed one Avoidance(true)
    // directive, the GCS clamp off. Act_RevertCam.
    void RevertStaticCam();
    // The attitude of objA towards objB (SetObjectAttitude) and of the rest of objA's
    // formation when objA is an NPC leading it or flying alone; the reputation of each
    // non-mission solar involved is kept once by the mission. Returns objA's attitude.
    // Act_SetVibe / SetVibeLbl / SetVibeLblToShip / SetVibeShipToLbl.
    float SetObjectVibe(unsigned int objA, unsigned int objB, float lo, float hi);

    // MISSION_START: every trigger of m_InitiallyActive is activated.
    void ActivateInitialMissionTriggers();
    // The nag with id deleted and erased, then nag inserted under id (deleted when the insert
    // fails).
    void ReplaceNag(unsigned int id, CMissionNag* nag);

    TriggerMap const& GetTriggerMap() const { return m_TriggerMap; }
    // Queues target's activation by source (unique keys: no insert when target is queued).
    void AddPendingActivation(unsigned int target, unsigned int source)
    {
        m_PendingActivations.insert(std::map<unsigned int, unsigned int>::value_type(target, source));
    }
    void AddTimer(MissionTimer const& timer) { m_Timers.push_back(timer); }
    void SetNagClamp(unsigned char value) { m_NagClamp = value; }
    MissionNNPath const& GetNNPath() const { return m_NNPath; }
    MissionNNPath& GetNNPath() { return m_NNPath; }
    IStoryMissionEvents* GetStoryEvents() const { return m_StoryEvents; }
    int GetJoinedChapter() const { return m_JoinedChapter; }
    void SetCutsceneActive(unsigned char value) { m_CutsceneActive = value; }
    // The four reputation pop-up members, stored in this order.
    void SetRepPopUp(unsigned char shown, unsigned char armed, unsigned int systemID,
                     std::vector<unsigned int> const& groups)
    {
        m_RepPopUpShown = shown;
        m_RepPopUpArmed = armed;
        m_RepPopUpSystemID = systemID;
        m_RepPopUpGroups = groups;
    }
    void SetSaveTriggerID(unsigned int value) { m_SaveTriggerID = value; }
    std::list<MissionRTC> const& GetRTCScripts() const { return m_RTCScripts; }
    void AddRTCScript(MissionRTC const& script) { m_RTCScripts.push_back(script); }
    std::list<FixedString<0x30>> const& GetFriendlyFireOffLabels() const { return m_FriendlyFireOffLabels; }
    void AddFriendlyFireOffLabel(FixedString<0x30> const& label) { m_FriendlyFireOffLabels.push_back(label); }
    unsigned int GetCurrentLocationID() const { return m_CurrentLocationID; }
    float GetElapsedTime() const { return m_ElapsedTime; }

protected:
    // Trigger engine members.
    TriggerMap m_TriggerMap;                                   // all triggers by id
    std::list<TriggerMap::iterator> m_ActiveTriggers;          // active (map nodes)
    std::map<unsigned int, unsigned int> m_PendingActivations;  // target -> source id
    std::map<unsigned int, unsigned int> m_InitiallyActive;     // InitState ACTIVE ids
    std::list<MissionTimer> m_Timers;                          // delayed actions
public:
    // map<id, nag object> (unique keys; Act_NagGreet / Act_NagDistTowards /
    // Act_NagDistLeaving insert, Act_NagOff erases, DispatchNagMessage gets the messages,
    // EndMission / the destructor delete every value). MissionNag.h.
    std::map<unsigned int, CMissionNag*> Nags;
protected:
    unsigned char m_NagClamp = 0;
    MissionNNPath m_NNPath;
    IStoryMissionEvents* m_StoryEvents;                         // from the create parms
    int m_PreviousMissionState;                                 // (ctor 2)
    int m_MissionState;                                         // desired (ctor 2)

    // When 1, SetDesiredMissionState drops FAIL requests. Only the ctor writes it: the
    // original stores 0; here it stores freelancer.ini [Developer] missions_cannot_fail
    // (ContentMissionsCannotFail).
    unsigned char m_IgnoreFail;
    // (mission ctor): the story chapter that starts this mission (CStory::StartMission's
    // STORY_CHAPTER_MISSIONxx). Nothing reads it.
    int m_StartChapter;
    // (mission ctor): the chapter reported to the story (OnMissionEvent) when the group
    // joins the mission and when it succeeds. On the join CStory sets it as the mission number;
    // on the success CStory picks the next mission by it.
    int m_JoinedChapter;
    int m_StoryCue;                                             // "story_cue" (ctor 0)
    // The story mission's title string id (21800 + 200 per mission), set by each mission ctor
    // through SetChapter; nothing reads it.
    unsigned int m_TitleStringID;
    // (mission ctor): string id of the description of the save made when the group joins
    // the mission (JoinMissionAsGroup -> pub::Player::SetMsnID notify -> MISSIONSAVEA ->
    // PlayerData::MissionSave's descripStrID); 32000 + 100 per story mission.
    unsigned int m_JoinSaveStringID;
    // (ctor 0): set with the cutscene clamps by Act_CallThorn / Act_StaticCam, cleared
    // by RevertStaticCam. Nothing in the script mission reads it.
    unsigned char m_CutsceneActive;
    // The reputation pop-up is up (OnSystemEnterPopUp sets it, POP_UP_DIALOG answers it).
    unsigned char m_RepPopUpShown;
    // The reputation pop-up is armed (cleared by the answer and the acceptance).
    unsigned char m_RepPopUpArmed;
    unsigned int m_RepPopUpSystemID;                            // system the pop-up waits for
    std::vector<unsigned int> m_RepPopUpGroups;                 // groups set to 0.6 on "yes"
    // Trigger id of the last Act_Save; written by the trigger save as "trigger = %u".
    unsigned int m_SaveTriggerID = 0;
    // (ctor 1): mad-lib id shown with the state change (Act_ChangeState,
    // GUIDE_NOT_FOLLOWED, CheckFriendlyFire).
    unsigned int m_StateMessageID;
    // (ctor 0): objectives need a renumber (base enter / space enter clear it).
    unsigned char m_NeedsObjectiveRenumber;
    // Started RTC scripts. Pushed by Mission_01b and StartRTCScript's callers; walked by
    // ReleaseRTCScripts, OnBaseExit and Cnd_RTCDone.
    std::list<MissionRTC> m_RTCScripts;
    // Labels named by Act_DisableFriendlyFire (which appends each one not yet listed).
    std::list<FixedString<0x30>> m_FriendlyFireOffLabels;
    // Location id of the player's last location enter on a base (LOCATION_ENTER). The
    // original ctor does not write it; here it starts at 0. Read by Cnd_CharSelect /
    // Cnd_RumorHeard.
    unsigned int m_CurrentLocationID = 0;
    // Mission time in seconds (ctor 0; each HEARTBEAT adds the frame time).
    // Read by Cnd_NPCSystemEnter and Cnd_TetherBroke.
    float m_ElapsedTime = 0.0f;
public:
    std::list<MissionAmbientScene> AmbientScenes;
protected:
    // Costumes of the [Dialog] "line = ..., Player" speakers (LoadMission, unique by
    // Costume::operator==), sent as CCostumeHint on space enter (OnSpaceEnter).
    std::vector<Costume> m_DialogCostumes;

public:
    // The unique push_back of a speaker costume into m_DialogCostumes, used by LoadMission
    // [Dialog] and the comm Acts.
    void AddDialogCostume(Costume const* speakerCostume);

    // The LoadMission [Trigger] branch: the values of one [Trigger] section
    // ("nickname" builds and inserts a trigger through Trigger::Load, "State" is read and dropped).
    void LoadTriggerSection(INIReader* reader);

    // Activate the trigger with *triggerID (no-op when unknown or already listed).
    void ActivateTrigger(unsigned int const* triggerID);

    // Drop *triggerID from the active list (State = INACTIVE) and from the
    // pending-activation map.
    void DeactivateTrigger(unsigned int const* triggerID);

    // Run message *eventID through the active triggers, then drain pending activations queued
    // by Act_ActTrig.
    void DispatchTriggerEvent(pub::Controller::Message const* eventID, void const* eventParms);

    // Every script of m_RTCScripts whose path equals path->Data is marked finished; when the
    // player stands in the mission's location (m_CurrentLocationID) of their base, the bar
    // character named by the script's role gets its behavior cleared (-1). Act_RemoveRTC,
    // Mission_01b.
    void RemoveRTC(FixedString<0x80> const* path);

    // When the player's ship is farther than sqrt(radiusSq) from *position, relocate it there.
    // Act_MovePlayer.
    void MovePlayer(Vector const* position, float radiusSq);

    // Count the delayed-action list down by deltaSeconds and run expired ones.
    void TickTimers(float deltaSeconds);

    // SYSTEM_ENTER moves the nags of the entering player to its system; unless m_NagClamp is
    // set, every nag listening to messageID gets it, and a done one is unlinked (its object is
    // not freed).
    void DispatchNagMessage(pub::Controller::Message messageID, void const* messageParms);
};
