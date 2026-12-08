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
#include "Common/ScriptBehavior.h" // ScriptEntryKind

// One script slot of a sequence (0x40 bytes; ctor LAB_00454e20, dtor LAB_00454d70).
struct GFScriptEntry
{
    GFScriptEntry();
    ~GFScriptEntry();

    // FUN_00454820 (thiscall, RET 8) -- a new Script bound to Room / Seq, framed by Frame. A
    // second run reloads the engine from the file first.
    GFScript* Create(CRoomRuntime* inRoom, GFScriptSequence* inSeq);

    GFScript* Script;       // +0x00
    IScriptEngine* Engine;   // +0x04
    char* ScriptFile;        // +0x08 malloc'd
    Csys Frame;              // +0x0c
    int Kind;                // +0x3c a ScriptEntryKind (FUN_00455fc0)
};

struct GFScriptSequence
{
    // FUN_00454920.
    GFScriptSequence();
    // FUN_00454bb0 -- stopped first unless already (FUN_004554c0(1)); entries, names, the
    // pending object, props and characters deleted.
    ~GFScriptSequence();

    // FUN_00454e80 (thiscall, RET 4) -- +0x120 = malloc copy of InName.
    void SetName(char const* inName);
    // FUN_00454eb0 (thiscall, RET 0x10) -- append a script: file, kind, frame; the engine loaded
    // from the file when none is given. No capacity check (retail).
    void AddScript(char const* file, int inKind, Csys const* inFrame, IScriptEngine* inEngine);
    // FUN_00454f30 (thiscall, RET 0x14) -- +0xc8..+0xd0 and the two text blocks.
    void SetDialog(int inOfferType, int inOfferID, int inOfferKind, FmtStr const& dialogName, FmtStr const& dialogDescription);
    // FUN_00454f80 -- play: the setup (FUN_00455290), the first script, active.
    void Play();
    // FUN_00454fb0 (thiscall, RET 4) -- start entry Index.
    void StartEntry(int index);
    // FUN_00455290 -- the room camera saved, the scripts' animations / audio flags gathered.
    void Setup();
    // FUN_004554c0 (thiscall, RET 4) -- once: location change, player / camera / audio restored,
    // animations released, callback.
    void StopPlayback(unsigned char arg);
    // FUN_004557d0 (thiscall) -- the multiplayer group offer was answered (IClient slot 114):
    // DAT_00673350 cleared; with the offer dialog up it is closed and the script resumes.
    void OnMissionOfferAnswered();
    // FUN_00455850 (thiscall, RET 8) -- open the kind-1 offer: NN_OfferDialog
    // "ScriptSequence_OfferDialog" into +0x108 with the type / text of +0xc8, a single button
    // unless a Decline branch (kind 3) follows. bHasAcceptBranch is not read.
    void ShowOfferDialog(unsigned char hasAcceptBranch, unsigned char hasDeclineBranch);
    // LAB_004559b0 (cdecl) -- the offer's answer: IServer::MissionResponse, then the dialog
    // closed and the script resumed (in multiplayer group offers only once the server answered).
    static void __cdecl OnOfferAnswer(void* context, int answer);
    // LAB_00455b10 (cdecl) -- the info dialog (kind 4) closed: +0x10d = 1, the dialog deleted,
    // the script resumed.
    static void __cdecl OnInfoDialogClosed(void* context, int answer);
    // FUN_00455b80 (thiscall, RET 8) -- append {Prop, Name}. Caller: FUN_0044e430.
    void AddProp(CObjectProp* prop, char const* propName);
    // FUN_00455ca0 -- every prop deleted, the list emptied. Caller: FUN_0044ed00.
    void ClearProps();
    // FUN_00455d20 (thiscall, RET 8) -- the first prop of Props whose engine instance (RoomObject
    // slot 6) is Instance gets bDetached (ObjectProp +0x48); none, nothing.
    void SetPropDetached(InstanceIndex instance, unsigned char detached);
    // FUN_00455d70 (thiscall, RET 8) -- append {Character, Name}. Caller: FUN_0044e870.
    void AddCharacter(CCharacterObject* character, char const* charName);
    // FUN_00455ed0 (thiscall, RET 4) -- the first character named CharName (stricmp), or null
    // (null for a null name).
    CCharacterObject* FindCharacter(char const* charName) const;
    // FUN_00455f50 (thiscall, RET 8) -- how many entries ahead the next one of Kinds is.
    int FindNextOfKinds(int const* kinds, int kindCount) const;
    // FUN_00455fc0 -- the entry that follows the current one.
    int NextEntryIndex() const;
    // FUN_00456150 (thiscall, RET 4) -- advance by Ms; true once the sequence is done.
    bool Update(int ms);
    // FUN_004562e0 -- the current script restarted (FUN_0044f950), playing again.
    void RestartCurrent();
    // FUN_00456300 (thiscall, RET 4) -- while playing, FUN_0044f9e0 on the current script.
    void AdvanceCurrent(float scale);

    struct Prop
    {
        CObjectProp* Prop;   // node +0x08
        std::string Name;    // node +0x0c
    };
    struct Character
    {
        CCharacterObject* Character; // node +0x08
        std::string Name;            // node +0x0c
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

    int m_BindMode;                  // +0x00 -> GFScript +0x50
    unsigned char m_Loop;           // +0x04 -> GFScript +0x54
    unsigned char m_OwnScript;      // +0x05 1 for a character's own script -> GFScript +0x55
    unsigned char m_Letterbox;      // +0x06 1: letterbox / cursor / hotspot lock around playback
    unsigned char m_Fade;           // +0x07 -> GFScript +0x5d
    unsigned char m_ApplySpatial;   // +0x08 1 -> GFScript +0x56
    unsigned char m_RestoreCamera;  // +0x09 1: the room camera restored at the stop
    unsigned char m_DuckAmbient;    // +0x0a the room ambience faded out while playing
    unsigned char m_DuckMusic;      // +0x0b the room music faded out while playing
    unsigned char m_DuckSlow;       // +0x0c the slow (config) fade instead of an instant one
    unsigned char m_SoundsUseFade;  // +0x0d -> GFScript +0x60; FUN_00456650's refresh gate
    unsigned char m_RestorePlayer;  // +0x0e 1: the player character's pose restored at the stop
    unsigned char m_HoldTime;       // +0x0f 1: FUN_00558bf0 at each script start
    int m_Priority;                  // +0x10 -> GFScript +0x58
    unsigned char m_PropsToRoom;    // +0x14 -> GFScript +0x5c
    unsigned char m_Skippable;      // +0x15 1: OnEvent(0xf) (LAB_00456840) sets m_Skip only when
                                   // set; CanSkipAll (FUN_004568a0) is false for a letterboxed 0
    unsigned char m_Transition;     // +0x16 set for room-entry, launch and dealer scripts; with the
                                   // skip_transition_scripts option (FUN_00454910) StartEntry
                                   // (FUN_00454fb0) starts such a skippable sequence skipped
    StopCallback m_Callback;        // +0x18 called at the stop with (+0x1c, +0x20, bArg)
    void* m_CallbackContext;               // +0x1c
    void* m_CallbackB;               // +0x20
    unsigned m_RTCID;                // +0x24 non-zero: IServer::RTCDone(session, it) at the stop
                                   //       (slot 69, +0x114); FUN_00435dd0 sets ScriptBehavior
                                   //       +0x25c
    unsigned m_Location;             // +0x28 the location to move to at the stop, 0 = none
    unsigned char m_Stopped;        // +0x2c 1 until Setup, 1 again after StopPlayback
    unsigned char m_Playing;        // +0x2d Play / RestartCurrent
    unsigned char m_Skip;           // +0x2e run the current script out
    unsigned char m_Findable;       // +0x2f FUN_00456540's flag; FUN_00456790 searches only these
    unsigned char m_PlayerSaved;    // +0x30 the player character's pose below was saved
    Csys m_PlayerCsys;               // +0x34 GFScript +0x64
    float m_PlayerFloorHeight;       // +0x64 GFScript +0x94
    void* m_PlayerDeformInstance;    // +0x68 GFScript +0x98
    CCharacterObject* m_PlayerCharacter; // +0x6c GFScript +0x9c
    float m_CameraPos[3];            // +0x70 the room camera at Setup
    float m_CameraOrient[9];           // +0x7c
    float m_CameraHalfFovX;          // +0xa0
    float m_CameraZNear;             // +0xa4
    float m_CameraZFar;              // +0xa8
    unsigned char m_HasAmbient;     // +0xac a script plays BackgroundAmbient
    unsigned char m_HasMusic;       // +0xad a script plays BackgroundMusic
    CRoomRuntime* m_Room;            // +0xb0
    GFScriptEntry* m_Entries;       // +0xb4 new[0x20]
    int m_Capacity;                  // +0xb8 0x20
    int m_Count;                     // +0xbc
    int m_Current;                   // +0xc0 -1 = none
    unsigned char m_Active;         // +0xc4
    int m_OfferType;                 // +0xc8 FUN_00454f30's first argument, the behavior's
                                   //       CharacterDialogType: picks the NN_OfferDialog type
                                   //       and text (FUN_00455850); a mission is the
                                   //       multiplayer group offer (FUN_004559b0 /
                                   //       FUN_00455fc0)
    int m_OfferID;                   // +0xcc IServer::MissionResponse offer id (FUN_004559b0)
    int m_OfferKind;                 // +0xd0 its pub::Controller::MissionOfferKind
    FmtStr m_DialogName;            // +0xd4 the offer text of a bribe, a mission, an info offer
    FmtStr m_DialogDescription;            // +0xec the offer text of a rumor; the info text (info entry)
    unsigned char m_OfferShown;     // +0x104 the kind-1 NN_OfferDialog is up
    unsigned char m_OfferAnswered;  // +0x105 FUN_004559b0 sent the answer
    unsigned char m_OfferAccepted;  // +0x106 the answer was Accept
    CNNOfferDialog* m_OfferDialog;    // +0x108 FUN_00455850's "ScriptSequence_OfferDialog"
    unsigned char m_InfoShown;      // +0x10c the kind-4 NN_OfferDialog is up
    unsigned char m_InfoClosed;     // +0x10d FUN_00455b10 ran
    CNNOfferDialog* m_InfoDialog;     // +0x110 "ScriptSequence_InfoDialog" (StartEntry kind 4)
    GFMirrorDatabase m_Mirror;      // +0x114
    char* m_Name;                    // +0x120
    std::list<Character> m_Characters; // +0x124 (head +0x128, size +0x12c)
    std::list<Prop> m_Props;        // +0x130 (head +0x134, size +0x138)

private:
    GFScriptSequence(GFScriptSequence const&) = delete;
    GFScriptSequence& operator=(GFScriptSequence const&) = delete;
};

// The object at DAT_0066d2d0 (sequence half; the fade half is SoundConfig.cpp). Its Event::
// Handler face (vtable 0x005ce114, one slot LAB_00456840) takes KeyMap id 0xf.
class CGFScriptManager : public CEventHandler
{
public:
    // FUN_00456360 (static init LAB_00456330) is the implicit constructor: the CEventHandler base,
    // the empty list; the fade half it zeroes (+0x10..+0x20) is SoundConfig.cpp's GAudioFade.
    CGFScriptManager() = default;
    // FUN_004563d0 (the atexit LAB_00456350) -- every sequence still listed deleted (FUN_00454bb0
    // + operator delete), then the list and the CEventHandler base (FUN_00576010).
    ~CGFScriptManager();

    // FUN_00456540 (thiscall, RET 8) -- a new sequence for Room with 0x20 empty entries,
    // appended.
    GFScriptSequence* CreateSequence(CRoomRuntime* room, unsigned char findable);
    // FUN_00456650 (thiscall, RET 4) -- every sequence advanced (the finished ones deleted),
    // then the Gf fade advanced by Ms * 0.001 and, when it moved, identity slot 21 on every
    // spawned object of the current script of each sequence with +0x0d.
    void Update(int ms);
    // FUN_00456740 (thiscall, RET 8) -- FUN_0044f970 on the current script of every playing
    // sequence of Room. Caller: the room draw FUN_0044b570.
    void DrawEffects(CRoomRuntime* room, ICamera* camera);
    // FUN_00456790 (thiscall, RET 8) -- the first created (not reference) entity of Type named
    // EntityName among the current scripts of the findable sequences, or null.
    CThornComponent* FindCreatedEntity(int type, char const* entityName);
    // LAB_00456840 (vtable slot 0) -- event 0xf: every letterboxed sequence is marked to skip
    // (when playing and +0x15), and FUN_0045b3c0 runs when there was one; true then.
    bool OnEvent(unsigned msgID) override;
    // FUN_004568a0 -- false while a letterboxed sequence without +0x15 exists.
    bool CanSkipAll() const;
    // FUN_004568d0 (thiscall, RET 4) -- Sequence deleted and taken out, if listed.
    void DestroySequence(GFScriptSequence* sequence);
    // FUN_00456930 -- every sequence deleted. Caller: RoomControl FUN_00449420.
    void DestroyAll();
    // FUN_004564d0 -- register id 0xf. Callers: the base enter FUN_005588a0 and the intro.
    void RegisterEvents();
    // FUN_004564e0 -- every sequence deleted, id 0xf unregistered. Callers: the base leave
    // FUN_00558a50 and the menu driver.
    void Shutdown();

private:
    std::list<GFScriptSequence*> m_Sequences; // +0x08 head, +0x0c size
};

extern CGFScriptManager g_GFScriptManager;

// FUN_00454910 -- DAT_0066d304, set by the option callback LAB_004548f0 (value < 0.5). Read by
// FUN_00454fb0 for the skip latch.
bool GFScriptSequenceSkipLatch();
// LAB_004548f0 (cdecl, float) -- DAT_0066d304 = Value < 0.5 (a NaN keeps 0).
void GFScriptSequenceSetSkipOption(float value);
