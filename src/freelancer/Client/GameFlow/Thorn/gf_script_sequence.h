// Declarations of the Gf script sequence: FGfScriptEntry (one script slot), FGfScriptSequence
// (scripts played one after another), FGfScriptManager (the list of live sequences) and the
// skip-transition option latch.
//
// Implemented in gf_script_sequence.cpp; FGfScript is declared in gf_script.h.
//
// Retail: freelancer.exe, Client\Gf\ScriptSequence.cpp.

#pragma once

#include "GameFlow/Thorn/gf_script.h"

// One script slot of a sequence (0x40 bytes; ctor LAB_00454e20, dtor LAB_00454d70).
struct FGfScriptEntry
{
    FGfScriptEntry();
    ~FGfScriptEntry();

    // FUN_00454820 (thiscall, RET 8) -- a new Script bound to Room / Seq, framed by Frame. A
    // second run reloads the engine from the file first.
    FGfScript* Create(FRoomRuntime* InRoom, FGfScriptSequence* InSeq);

    FGfScript* Script;       // +0x00
    IScriptEngine* Engine;   // +0x04
    char* ScriptFile;        // +0x08 malloc'd
    Csys Frame;              // +0x0c
    int Kind;                // +0x3c 0 plain, 1 / 4 / 6 dialog kinds, 5 traffic (FUN_00455fc0)
};

struct FGfScriptSequence
{
    // FUN_00454920.
    FGfScriptSequence();
    // FUN_00454bb0 -- stopped first unless already (FUN_004554c0(1)); entries, names, the
    // pending object, props and characters deleted.
    ~FGfScriptSequence();

    // FUN_00454e80 (thiscall, RET 4) -- +0x120 = malloc copy of InName.
    void SetName(char const* InName);
    // FUN_00454eb0 (thiscall, RET 0x10) -- append a script: file, kind, frame; the engine loaded
    // from the file when none is given. No capacity check (retail).
    void AddScript(char const* File, int InKind, Csys const* InFrame, IScriptEngine* InEngine);
    // FUN_00454f30 (thiscall, RET 0x14) -- +0xc8..+0xd0 and the two text blocks.
    void SetDialog(int InOfferType, int InOfferId, int InOfferKind, FmtStr const& TextA, FmtStr const& TextB);
    // FUN_00454f80 -- play: the setup (FUN_00455290), the first script, active.
    void Play();
    // FUN_00454fb0 (thiscall, RET 4) -- start entry Index.
    void StartEntry(int Index);
    // FUN_00455290 -- the room camera saved, the scripts' animations / audio flags gathered.
    void Setup();
    // FUN_004554c0 (thiscall, RET 4) -- once: location change, player / camera / audio restored,
    // animations released, callback.
    void StopPlayback(unsigned char bArg);
    // FUN_004557d0 (thiscall) -- the multiplayer group offer was answered (IClient slot 114):
    // DAT_00673350 cleared; with the offer dialog up it is closed and the script resumes.
    void OnMissionOfferAnswered();
    // FUN_00455850 (thiscall, RET 8) -- open the kind-1 offer: NN_OfferDialog
    // "ScriptSequence_OfferDialog" into +0x108 with the type / text of +0xc8, a single button
    // unless a Decline branch (kind 3) follows. bHasAcceptBranch is not read.
    void ShowOfferDialog(unsigned char bHasAcceptBranch, unsigned char bHasDeclineBranch);
    // LAB_004559b0 (cdecl) -- the offer's answer: IServer::MissionResponse, then the dialog
    // closed and the script resumed (in multiplayer group offers only once the server answered).
    static void __cdecl OnOfferAnswer(void* Context, int Answer);
    // LAB_00455b10 (cdecl) -- the info dialog (kind 4) closed: +0x10d = 1, the dialog deleted,
    // the script resumed.
    static void __cdecl OnInfoDialogClosed(void* Context, int Answer);
    // FUN_00455b80 (thiscall, RET 8) -- append {Prop, Name}. Caller: FUN_0044e430.
    void AddProp(FObjectProp* Prop, char const* PropName);
    // FUN_00455ca0 -- every prop deleted, the list emptied. Caller: FUN_0044ed00.
    void ClearProps();
    // FUN_00455d20 (thiscall, RET 8) -- the first prop of Props whose engine instance (RoomObject
    // slot 6) is Instance gets bDetached (ObjectProp +0x48); none, nothing.
    void SetPropDetached(InstanceIndex Instance, unsigned char bDetached);
    // FUN_00455d70 (thiscall, RET 8) -- append {Character, Name}. Caller: FUN_0044e870.
    void AddCharacter(FCharacterObject* Character, char const* CharName);
    // FUN_00455ed0 (thiscall, RET 4) -- the first character named CharName (stricmp), or null
    // (null for a null name).
    FCharacterObject* FindCharacter(char const* CharName) const;
    // FUN_00455f50 (thiscall, RET 8) -- how many entries ahead the next one of Kinds is.
    int FindNextOfKinds(int const* Kinds, int KindCount) const;
    // FUN_00455fc0 -- the entry that follows the current one.
    int NextEntryIndex() const;
    // FUN_00456150 (thiscall, RET 4) -- advance by Ms; true once the sequence is done.
    bool Update(int Ms);
    // FUN_004562e0 -- the current script restarted (FUN_0044f950), playing again.
    void RestartCurrent();
    // FUN_00456300 (thiscall, RET 4) -- while playing, FUN_0044f9e0 on the current script.
    void AdvanceCurrent(float Scale);

    struct FProp
    {
        FObjectProp* Prop;   // node +0x08
        std::string Name;    // node +0x0c
    };
    struct FCharacter
    {
        FCharacterObject* Character; // node +0x08
        std::string Name;            // node +0x0c
    };

    typedef void(__cdecl* FStopCallback)(void* A, void* B, unsigned char bArg);

    int BindMode;                  // +0x00 -> FGfScript +0x50
    unsigned char bLoop;           // +0x04 -> FGfScript +0x54
    unsigned char bOwnScript;      // +0x05 1 for a character's own script -> FGfScript +0x55
    unsigned char bLetterbox;      // +0x06 1: letterbox / cursor / hotspot lock around playback
    unsigned char bFade;           // +0x07 -> FGfScript +0x5d
    unsigned char bApplySpatial;   // +0x08 1 -> FGfScript +0x56
    unsigned char bRestoreCamera;  // +0x09 1: the room camera restored at the stop
    unsigned char bDuckAmbient;    // +0x0a the room ambience faded out while playing
    unsigned char bDuckMusic;      // +0x0b the room music faded out while playing
    unsigned char bDuckSlow;       // +0x0c the slow (config) fade instead of an instant one
    unsigned char bSoundsUseFade;  // +0x0d -> FGfScript +0x60; FUN_00456650's refresh gate
    unsigned char bRestorePlayer;  // +0x0e 1: the player character's pose restored at the stop
    unsigned char bHoldTime;       // +0x0f 1: FUN_00558bf0 at each script start
    int Priority;                  // +0x10 -> FGfScript +0x58
    unsigned char bPropsToRoom;    // +0x14 -> FGfScript +0x5c
    unsigned char bSkippable;      // +0x15 1: OnEvent(0xf) (LAB_00456840) sets bSkip only when
                                   // set; CanSkipAll (FUN_004568a0) is false for a letterboxed 0
    unsigned char bTransition;     // +0x16 set for room-entry, launch and dealer scripts; with the
                                   // skip_transition_scripts option (FUN_00454910) StartEntry
                                   // (FUN_00454fb0) starts such a skippable sequence skipped
    unsigned char Pad17;
    FStopCallback Callback;        // +0x18 called at the stop with (+0x1c, +0x20, bArg)
    void* CallbackA;               // +0x1c
    void* CallbackB;               // +0x20
    unsigned RtcId;                // +0x24 non-zero: IServer::RTCDone(session, it) at the stop
                                   //       (slot 69, +0x114); FUN_00435dd0 sets ScriptBehavior
                                   //       +0x25c
    unsigned Location;             // +0x28 the location to move to at the stop, 0 = none
    unsigned char bStopped;        // +0x2c 1 until Setup, 1 again after StopPlayback
    unsigned char bPlaying;        // +0x2d Play / RestartCurrent
    unsigned char bSkip;           // +0x2e run the current script out
    unsigned char bFindable;       // +0x2f FUN_00456540's flag; FUN_00456790 searches only these
    unsigned char bPlayerSaved;    // +0x30 the player character's pose below was saved
    unsigned char Pad31[3];
    Csys PlayerCsys;               // +0x34 FGfScript +0x64
    float PlayerFloorHeight;       // +0x64 FGfScript +0x94
    void* PlayerDeformInstance;    // +0x68 FGfScript +0x98
    FCharacterObject* PlayerCharacter; // +0x6c FGfScript +0x9c
    float CameraPos[3];            // +0x70 the room camera at Setup
    float CameraOrient[9];           // +0x7c
    float CameraHalfFovX;          // +0xa0
    float CameraZNear;             // +0xa4
    float CameraZFar;              // +0xa8
    unsigned char bHasAmbient;     // +0xac a script plays BackgroundAmbient
    unsigned char bHasMusic;       // +0xad a script plays BackgroundMusic
    unsigned char PadAE[2];
    FRoomRuntime* Room;            // +0xb0
    FGfScriptEntry* Entries;       // +0xb4 new[0x20]
    int Capacity;                  // +0xb8 0x20
    int Count;                     // +0xbc
    int Current;                   // +0xc0 -1 = none
    unsigned char bActive;         // +0xc4
    unsigned char PadC5[3];
    int OfferType;                 // +0xc8 FUN_00454f30's first argument: 1..4 pick the
                                   //       NN_OfferDialog type and text (FUN_00455850); 3 is
                                   //       the multiplayer group offer (FUN_004559b0 /
                                   //       FUN_00455fc0)
    int OfferId;                   // +0xcc IServer::MissionResponse offer id (FUN_004559b0)
    int OfferKind;                 // +0xd0 its pub::Controller::EMissionOfferKind
    FmtStr DialogTextA;            // +0xd4 the offer text of types 1, 3, 4
    FmtStr DialogTextB;            // +0xec the offer text of type 2; the info text (kind 4)
    unsigned char bOfferShown;     // +0x104 the kind-1 NN_OfferDialog is up
    unsigned char bOfferAnswered;  // +0x105 FUN_004559b0 sent the answer
    unsigned char bOfferAccepted;  // +0x106 the answer was Accept
    unsigned char Pad107;
    NnOfferDialog* OfferDialog;    // +0x108 FUN_00455850's "ScriptSequence_OfferDialog"
    unsigned char bInfoShown;      // +0x10c the kind-4 NN_OfferDialog is up
    unsigned char bInfoClosed;     // +0x10d FUN_00455b10 ran
    unsigned char Pad10E[2];
    NnOfferDialog* InfoDialog;     // +0x110 "ScriptSequence_InfoDialog" (StartEntry kind 4)
    FGfMirrorDatabase Mirror;      // +0x114
    char* Name;                    // +0x120
    std::list<FCharacter> Characters; // +0x124 (head +0x128, size +0x12c)
    std::list<FProp> Props;        // +0x130 (head +0x134, size +0x138)

private:
    FGfScriptSequence(FGfScriptSequence const&) = delete;
    FGfScriptSequence& operator=(FGfScriptSequence const&) = delete;
};

// The object at DAT_0066d2d0 (sequence half; the fade half is sound_config.cpp). Its Event::
// Handler face (vtable 0x005ce114, one slot LAB_00456840) takes KeyMap id 0xf.
class FGfScriptManager : public EventHandler
{
public:
    // FUN_00456360 (static init LAB_00456330) is the implicit constructor: the EventHandler base,
    // the empty list; the fade half it zeroes (+0x10..+0x20) is sound_config.cpp's GAudioFade.
    FGfScriptManager() = default;
    // FUN_004563d0 (the atexit LAB_00456350) -- every sequence still listed deleted (FUN_00454bb0
    // + operator delete), then the list and the EventHandler base (FUN_00576010).
    ~FGfScriptManager();

    // FUN_00456540 (thiscall, RET 8) -- a new sequence for Room with 0x20 empty entries,
    // appended.
    FGfScriptSequence* CreateSequence(FRoomRuntime* Room, unsigned char bFindable);
    // FUN_00456650 (thiscall, RET 4) -- every sequence advanced (the finished ones deleted),
    // then the Gf fade advanced by Ms * 0.001 and, when it moved, identity slot 21 on every
    // spawned object of the current script of each sequence with +0x0d.
    void Update(int Ms);
    // FUN_00456740 (thiscall, RET 8) -- FUN_0044f970 on the current script of every playing
    // sequence of Room. Caller: the room draw FUN_0044b570.
    void DrawEffects(FRoomRuntime* Room, ICamera* Camera);
    // FUN_00456790 (thiscall, RET 8) -- the first created (not reference) entity of Type named
    // EntityName among the current scripts of the findable sequences, or null.
    FThornComponent* FindCreatedEntity(int Type, char const* EntityName);
    // LAB_00456840 (vtable slot 0) -- event 0xf: every letterboxed sequence is marked to skip
    // (when playing and +0x15), and FUN_0045b3c0 runs when there was one; true then.
    bool OnEvent(unsigned MsgId) override;
    // FUN_004568a0 -- false while a letterboxed sequence without +0x15 exists.
    bool CanSkipAll() const;
    // FUN_004568d0 (thiscall, RET 4) -- Sequence deleted and taken out, if listed.
    void DestroySequence(FGfScriptSequence* Sequence);
    // FUN_00456930 -- every sequence deleted. Caller: RoomControl FUN_00449420.
    void DestroyAll();
    // FUN_004564d0 -- register id 0xf. Callers: the base enter FUN_005588a0 and the intro.
    void RegisterEvents();
    // FUN_004564e0 -- every sequence deleted, id 0xf unregistered. Callers: the base leave
    // FUN_00558a50 and the menu driver.
    void Shutdown();

    std::list<FGfScriptSequence*> Sequences; // +0x08 head, +0x0c size
};

extern FGfScriptManager G_GfScriptManager;

// FUN_00454910 -- DAT_0066d304, set by the option callback LAB_004548f0 (value < 0.5). Read by
// FUN_00454fb0 for the skip latch.
bool GfScriptSequenceSkipLatch();
// LAB_004548f0 (cdecl, float) -- DAT_0066d304 = Value < 0.5 (a NaN keeps 0).
void GfScriptSequenceSetSkipOption(float Value);
