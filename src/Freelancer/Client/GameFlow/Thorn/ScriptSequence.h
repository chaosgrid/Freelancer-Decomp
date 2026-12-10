// Declarations of the Gf script sequence: GFScriptEntry (one script slot), GFScriptSequence
// (scripts played one after another), CGFScriptManager (the list of live sequences) and the
// skip-transition option latch.
//
// Implemented in ScriptSequence.cpp; GFScript is declared in Script.h.
//
// Retail: freelancer.exe, Client\Gf\ScriptSequence.cpp.

#pragma once

#include "Script.h"
#include "Common/FmtStr.h"
#include "Common/ScriptBehavior.h"

// One script slot of a sequence.
struct GFScriptEntry
{
    GFScriptEntry();
    ~GFScriptEntry();

    // A new Script bound to inRoom / inSeq, framed by Frame. A
    // second run reloads the engine from the file first.
    GFScript* Create(CRoomRuntime* inRoom, GFScriptSequence* inSeq);

    GFScript* Script;
    IScriptEngine* Engine;
    char* ScriptFile;        // malloc'd
    Csys Frame;
    int Kind;                // a ScriptEntryKind (GFScriptSequence::NextEntryIndex)
};

struct GFScriptSequence
{
    GFScriptSequence();
    // Stopped first unless already (StopPlayback(1)); entries, names, the pending object,
    // props and characters deleted.
    ~GFScriptSequence();

    // m_Name = malloc copy of inName.
    void SetName(char const* inName);
    // Append a script: file, kind, frame; the engine loaded from the file when none is given.
    // No capacity check, as in the original.
    void AddScript(char const* file, int inKind, Csys const* inFrame, IScriptEngine* inEngine);
    // m_OfferType, m_OfferID, m_OfferKind and the two text blocks.
    void SetDialog(int inOfferType, int inOfferID, int inOfferKind, FmtStr const& dialogName, FmtStr const& dialogDescription);
    // Play: the setup (Setup), the first script, active.
    void Play();
    // Start entry index.
    void StartEntry(int index);
    // The room camera saved, the scripts' animations / audio flags gathered.
    void Setup();
    // Once: location change, player / camera / audio restored, animations released, callback.
    void StopPlayback(unsigned char arg);
    // The multiplayer group offer was answered (IClient): the mission offer sequence cleared;
    // with the offer dialog up it is closed and the script resumes.
    void OnMissionOfferAnswered();
    // Open the kind-1 offer: CNNOfferDialog "ScriptSequence_OfferDialog" into m_OfferDialog
    // with the type / text of m_OfferType, a single button unless a Decline branch (kind 3)
    // follows. hasAcceptBranch is not read.
    void ShowOfferDialog(unsigned char hasAcceptBranch, unsigned char hasDeclineBranch);
    // The offer's answer: IServer::MissionResponse, then the dialog
    // closed and the script resumed (in multiplayer group offers only once the server answered).
    static void __cdecl OnOfferAnswer(void* context, int answer);
    // The info dialog (kind 4) closed: m_InfoClosed = 1, the dialog deleted,
    // the script resumed.
    static void __cdecl OnInfoDialogClosed(void* context, int answer);
    // Append {prop, propName}. Caller: GFScript::ResolveCompoundTarget.
    void AddProp(CObjectProp* prop, char const* propName);
    // Every prop deleted, the list emptied. Caller: GFScript::Teardown.
    void ClearProps();
    // The first prop of m_Props whose engine instance is instance gets detached
    // (CObjectProp::SetDetached); none, nothing.
    void SetPropDetached(InstanceIndex instance, unsigned char detached);
    // Append {character, charName}. Caller: GFScript::ResolveCharacter.
    void AddCharacter(CCharacterObject* character, char const* charName);
    // The first character named CharName (stricmp), or null
    // (null for a null name).
    CCharacterObject* FindCharacter(char const* charName) const;
    // How many entries ahead the next one of Kinds is.
    int FindNextOfKinds(int const* kinds, int kindCount) const;
    // The entry that follows the current one.
    int NextEntryIndex() const;
    // Advance by Ms; true once the sequence is done.
    bool Update(int ms);
    // The current script restarted (GFScript::Restart), playing again.
    void RestartCurrent();
    // While playing, GFScript::Advance on the current script.
    void AdvanceCurrent(float scale);

    struct Prop
    {
        CObjectProp* Prop;
        std::string Name;
    };
    struct Character
    {
        CCharacterObject* Character;
        std::string Name;
    };

    typedef void(__cdecl* StopCallback)(void* a, void* b, unsigned char arg);

    void SetBindMode(int bindMode) { m_BindMode = bindMode; }
    void SetLoop(unsigned char loop) { m_Loop = loop; }
    void SetOwnScript(unsigned char ownScript) { m_OwnScript = ownScript; }
    void SetLetterbox(unsigned char letterbox) { m_Letterbox = letterbox; }
    void SetFade(unsigned char fade) { m_Fade = fade; }
    void SetApplySpatial(unsigned char applySpatial) { m_ApplySpatial = applySpatial; }
    void SetRestoreCamera(unsigned char restoreCamera) { m_RestoreCamera = restoreCamera; }
    void SetDuckAmbient(unsigned char duckAmbient) { m_DuckAmbient = duckAmbient; }
    void SetDuckMusic(unsigned char duckMusic) { m_DuckMusic = duckMusic; }
    void SetSoundsUseFade(unsigned char soundsUseFade) { m_SoundsUseFade = soundsUseFade; }
    void SetRestorePlayer(unsigned char restorePlayer) { m_RestorePlayer = restorePlayer; }
    void SetHoldTime(unsigned char holdTime) { m_HoldTime = holdTime; }
    void SetPriority(int priority) { m_Priority = priority; }
    void SetPropsToRoom(unsigned char propsToRoom) { m_PropsToRoom = propsToRoom; }
    void SetSkippable(unsigned char skippable) { m_Skippable = skippable; }
    void SetTransition(unsigned char transition) { m_Transition = transition; }
    void SetCallback(StopCallback callback) { m_Callback = callback; }
    void SetCallbackContext(void* callbackA) { m_CallbackContext = callbackA; }
    void SetCallbackB(void* callbackB) { m_CallbackB = callbackB; }
    void SetRTCID(unsigned rtcID) { m_RTCID = rtcID; }
    void SetLocation(unsigned location) { m_Location = location; }
    // {Object, Name} appended to the mirror database (a null Name is "").
    void AddMirror(CCharacterObject* object, char const* objName) { m_Mirror.Add(object, objName); }

private:
    // The manager creates, walks and skips its sequences.
    friend class CGFScriptManager;

    int m_BindMode;                  // -> GFScript::m_BindMode
    unsigned char m_Loop;           // -> GFScript::m_Loop
    unsigned char m_OwnScript;      // 1 for a character's own script -> GFScript::m_OwnScript
    unsigned char m_Letterbox;      // 1: letterbox / cursor / hotspot lock around playback
    unsigned char m_Fade;           // -> GFScript::m_Fade
    unsigned char m_ApplySpatial;   // 1 -> GFScript::m_ApplySpatial
    unsigned char m_RestoreCamera;  // 1: the room camera restored at the stop
    unsigned char m_DuckAmbient;    // the room ambience faded out while playing
    unsigned char m_DuckMusic;      // the room music faded out while playing
    unsigned char m_DuckSlow;       // the slow (config) fade instead of an instant one
    // -> GFScript::m_SoundsUseFade; CGFScriptManager::Update refreshes the sounds only when set.
    unsigned char m_SoundsUseFade;
    unsigned char m_RestorePlayer;  // 1: the player character's pose restored at the stop
    unsigned char m_HoldTime;       // 1: HoldGameflowTime at each script start
    int m_Priority;                  // -> GFScript::m_Priority
    unsigned char m_PropsToRoom;    // -> GFScript::m_PropsToRoom
    // 1: OnEvent(USER_CANCEL) sets m_Skip only when set; CanSkipAll is false for a letterboxed 0.
    unsigned char m_Skippable;
    // Set for room-entry, launch and dealer scripts; with the skip_transition_scripts option
    // (GFScriptSequenceSkipLatch) StartEntry starts such a skippable sequence skipped.
    unsigned char m_Transition;
    // Called at the stop with (m_CallbackContext, m_CallbackB, arg).
    StopCallback m_Callback;
    void* m_CallbackContext;
    void* m_CallbackB;
    // Non-zero: IServer::RTCDone(session, it) at the stop; the character behavior's RTCID.
    unsigned m_RTCID;
    unsigned m_Location;             // the location to move to at the stop, 0 = none
    unsigned char m_Stopped;        // 1 until Setup, 1 again after StopPlayback
    unsigned char m_Playing;        // Play / RestartCurrent
    unsigned char m_Skip;           // run the current script out
    // CreateSequence's flag; FindCreatedEntity searches only these.
    unsigned char m_Findable;
    unsigned char m_PlayerSaved;    // the player character's pose below was saved
    Csys m_PlayerCsys;               // GFScript::m_PlayerCsys
    float m_PlayerFloorHeight;       // GFScript::m_PlayerFloorHeight
    void* m_PlayerDeformInstance;    // GFScript::m_PlayerDeformInstance
    CCharacterObject* m_PlayerCharacter; // GFScript::m_PlayerCharacter
    float m_CameraPos[3];            // the room camera at Setup
    float m_CameraOrient[9];
    float m_CameraHalfFovX;
    float m_CameraZNear;
    float m_CameraZFar;
    unsigned char m_HasAmbient;     // a script plays BackgroundAmbient
    unsigned char m_HasMusic;       // a script plays BackgroundMusic
    CRoomRuntime* m_Room;
    GFScriptEntry* m_Entries;       // new[0x20]
    int m_Capacity;
    int m_Count;
    int m_Current;                   // -1 = none
    unsigned char m_Active;
    // SetDialog's first argument, the behavior's CharacterDialogType: picks the CNNOfferDialog
    // type and text (ShowOfferDialog); a mission is the multiplayer group offer (OnOfferAnswer /
    // NextEntryIndex).
    int m_OfferType;
    int m_OfferID;                   // IServer::MissionResponse offer id (OnOfferAnswer)
    int m_OfferKind;                 // its pub::Controller::MissionOfferKind
    FmtStr m_DialogName;            // the offer text of a bribe, a mission, an info offer
    FmtStr m_DialogDescription;            // the offer text of a rumor; the info text (info entry)
    unsigned char m_OfferShown;     // the kind-1 CNNOfferDialog is up
    unsigned char m_OfferAnswered;  // OnOfferAnswer sent the answer
    unsigned char m_OfferAccepted;  // the answer was Accept
    CNNOfferDialog* m_OfferDialog;    // ShowOfferDialog's "ScriptSequence_OfferDialog"
    unsigned char m_InfoShown;      // the kind-4 CNNOfferDialog is up
    unsigned char m_InfoClosed;     // OnInfoDialogClosed ran
    CNNOfferDialog* m_InfoDialog;     // "ScriptSequence_InfoDialog" (StartEntry kind 4)
    GFMirrorDatabase m_Mirror;
    char* m_Name;
    std::list<Character> m_Characters;
    std::list<Prop> m_Props;

private:
    GFScriptSequence(GFScriptSequence const&) = delete;
    GFScriptSequence& operator=(GFScriptSequence const&) = delete;
};

// The live script sequences (the Gf fade that shares the object in the original is
// SoundConfig.cpp). Its event handler takes USER_CANCEL.
class CGFScriptManager : public CEventHandler
{
public:
    // The CEventHandler base, the empty list.
    CGFScriptManager() = default;
    // Every sequence still listed deleted, then the list and the CEventHandler base.
    ~CGFScriptManager();

    // A new sequence for room with 0x20 empty entries,
    // appended.
    GFScriptSequence* CreateSequence(CRoomRuntime* room, unsigned char findable);
    // Every sequence advanced (the finished ones deleted), then the Gf fade advanced by
    // ms * 0.001 and, when it moved, RefreshSound on every spawned object of the current script
    // of each sequence with m_SoundsUseFade.
    void Update(int ms);
    // GFScript::DrawEffects on the current script of every playing sequence of room. Caller:
    // CRoomRuntime::Draw.
    void DrawEffects(CRoomRuntime* room, ICamera* camera);
    // The first created (not reference) entity of type named entityName among the current
    // scripts of the findable sequences, or null.
    CThornComponent* FindCreatedEntity(int type, char const* entityName);
    // USER_CANCEL: every letterboxed sequence is marked to skip (when playing and m_Skippable),
    // and NNArrivalTextHurry runs when there was one; true then.
    bool OnEvent(unsigned msgID) override;
    // False while a letterboxed sequence without m_Skippable exists.
    bool CanSkipAll() const;
    // Sequence deleted and taken out, if listed.
    void DestroySequence(GFScriptSequence* sequence);
    // Every sequence deleted. Caller: RoomControl.
    void DestroyAll();
    // Register USER_CANCEL. Callers: EnterGameflowBase and the intro.
    void RegisterEvents();
    // Every sequence deleted, USER_CANCEL unregistered. Callers: LeaveGameflowBase and the menu
    // driver.
    void Shutdown();

private:
    std::list<GFScriptSequence*> m_Sequences;
};

extern CGFScriptManager g_GFScriptManager;

// The skip latch, set by the option callback GFScriptSequenceSetSkipOption (value < 0.5). Read
// by GFScriptSequence::StartEntry.
bool GFScriptSequenceSkipLatch();
// The skip_transition_scripts option callback: latch = value < 0.5 (a NaN sets it too).
void GFScriptSequenceSetSkipOption(float value);
