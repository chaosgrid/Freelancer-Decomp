// GFScriptSequence (scripts played one after another in a room) and CGFScriptManager (every
// live sequence), with the skip-transition latch.
//
// The classes are declared in ScriptSequence.h; GFScript is in Script.cpp.
//
// Retail: freelancer.exe, Client\Gf\ScriptSequence.cpp.

#include "ScriptSequence.h"

#include "DALib/DALib.h"
#include "Deformable2/IDeformable.h"
#include "GameFlow/CharacterInfoDB.h"
#include "Common/INIReader.h"   // RefreshLoadingProgress
#include "Common/CmnMisc.h"  // malloc_strcpy / malloc_strfree, SpaceflightLocationID
#include "Server/Pub.h"
#include "Server/IServer.h" // IServer::RTCDone / MissionResponse
#include "DACOM/DACOM.h"
#include "Common/Graphics/FadeToBlack.h"
#include "GameFlow/GF.h"
#include "GameFlow/CharacterObject.h" // CCharacterObject (slot 3, deleting dtor)
#include "ThornCamera.h"
#include "ScriptLight.h"
#include "ThornScene.h"
#include "ThornComponent.h"
#include "ScriptSound.h"
#include "Common/Mouse.h"
#include "NeuroNet/Missions/KnowledgeMap.h"  // KnowledgeMapLookupFmtStr (FUN_00459ad0)
#include "Network/LoginMgr.h"      // g_Server (DAT_0067ecd0)
#include "NeuroNet/NavMap/NNNavMap.h"      // NavMapRequestFocus (FUN_004a2aa0)
#include "NeuroNet/Dialogs/NNOfferDialog.h"
#include "Interface/WinFactory.h"    // WinFactoryCreate (FUN_0059db20)
#include "Common/Audio/ClientSoundArch.h"
#include "GameFlow/LocationController.h"
#include "NeuroNet/NNArrivalText.h"
#include "GameFlow/ObjectProp.h"
#include "Space/PlayerSpawn.h"   // GetPlayerConnectionID (DAT_00673344)
#include "GameFlow/RoomCamera.h"
#include "GameFlow/RoomControl.h"
#include "Common/Audio/ISound.h"
#include "Common/Audio/SoundConfig.h"
#include "SoundManager/SoundManager.h"
#include "Space/Letterbox.h"
#include "Thorn/Thorn.h"
#include "Port/TextOrEmpty.h"

#include <math.h>
#include <string.h>

CGFScriptManager g_GFScriptManager;

// Variables local to this file.
namespace
{
    // DAT_0066d304.
    bool g_GFScriptSequenceSkipLatch = false;
} // namespace

// LAB_004548f0 (the skip_transition_scripts option callback). Set when Value < 0.5
// (DAT_005c75e8); the x87 compare treats a NaN as less, so a NaN sets it too.
void GFScriptSequenceSetSkipOption(float value)
{
    g_GFScriptSequenceSkipLatch = false;
    if (!((double)value >= 0.5))
        g_GFScriptSequenceSkipLatch = true;
}

// FUN_00454910.
bool GFScriptSequenceSkipLatch()
{
    return g_GFScriptSequenceSkipLatch;
}

// Constants local to this file.
namespace
{
    char const* const g_ScriptSequenceFile = "E:\\FL\\Scratch\\Source\\Client\\Gf\\ScriptSequence.cpp";

    // The fixed-rate ducking of FUN_00455290 / FUN_004554c0: DAT_005ce05c (-20 dB) and
    // DAT_005ce060 (2.5 dB per second); 0x501502f9 (1e10) is "the ducking config".
    float const SEQUENCE_DUCK_DB = -20.0f;
    float const SEQUENCE_DUCK_RATE = 2.5f;
    float const USE_DUCKING_CONFIG = 1.0e10f;
} // namespace

// =========================================================================================
// GFScriptEntry
// =========================================================================================

// LAB_00454e20.
GFScriptEntry::GFScriptEntry()
    : m_Script(nullptr),
      m_Engine(nullptr),
      m_ScriptFile(nullptr),
      m_Kind(0)
{
    m_Frame.SetIdentity();
}

// LAB_00454d70. Everything goes back to the ctor's values.
GFScriptEntry::~GFScriptEntry()
{
    if (m_Script != nullptr)
        m_Script->Teardown();
    MallocStrfree(&m_ScriptFile);
    ThornScriptDestroy(&m_Engine);
    if (m_Script != nullptr)
        delete m_Script;
    m_Script = nullptr;
    m_Engine = nullptr;
    m_ScriptFile = nullptr;
    m_Frame.SetIdentity();
    m_Kind = 0;
}

// FUN_00454820. A second run reloads the engine from the file before the new script
// (operator new(0xb4)).
GFScript* GFScriptEntry::Create(CRoomRuntime* inRoom, GFScriptSequence* inSeq)
{
    if (m_Script != nullptr)
    {
        ThornScriptDestroy(&m_Engine);
        delete m_Script;
        m_Script = nullptr;
        // ThornScriptLoad in retail (FUN_00454820); the port refuses a path outside the data
        // folder.
        m_Engine = GFLoadScriptEngine(m_ScriptFile);
    }
    m_Script = new GFScript();
    m_Script->Init();
    m_Script->SetRoom(inRoom, inSeq);
    m_Script->SetFrame(m_Frame);
    return m_Script;
}

// =========================================================================================
// GFScriptSequence
// =========================================================================================

// FUN_00454920. Retail does not write +0x68 (m_PlayerDeformInstance) here; the port zeroes it.
GFScriptSequence::GFScriptSequence()
    : m_BindMode(0),
      m_Loop(0),
      m_OwnScript(0),
      m_Letterbox(1),
      m_Fade(0),
      m_ApplySpatial(1),
      m_RestoreCamera(1),
      m_DuckAmbient(0),
      m_DuckMusic(0),
      m_DuckSlow(0),
      m_SoundsUseFade(0),
      m_RestorePlayer(1),
      m_HoldTime(1),
      m_Priority(0),
      m_PropsToRoom(0),
      m_Skippable(1),
      m_Transition(0),
      m_Callback(nullptr),
      m_CallbackA(nullptr),
      m_CallbackB(nullptr),
      m_RTCID(0),
      m_Location(0),
      m_Stopped(1),
      m_Playing(0),
      m_Skip(0),
      m_Findable(0),
      m_PlayerSaved(0),
      m_PlayerFloorHeight(0.0f),
      m_PlayerDeformInstance(nullptr),
      m_PlayerCharacter(nullptr),
      m_CameraHalfFovX(0.0f),
      m_CameraZNear(0.0f),
      m_CameraZFar(0.0f),
      m_HasAmbient(0),
      m_HasMusic(0),
      m_Room(nullptr),
      m_Entries(nullptr),
      m_Capacity(0),
      m_Count(0),
      m_Current(-1),
      m_Active(0),
      m_OfferType(0),
      m_OfferID(0),
      m_OfferKind(0),
      m_OfferShown(0),
      m_OfferAnswered(0),
      m_OfferAccepted(0),
      m_OfferDialog(nullptr),
      m_InfoShown(0),
      m_InfoClosed(0),
      m_InfoDialog(nullptr),
      m_Name(nullptr)
{
    m_PlayerCsys.SetIdentity();
    int index = 0;
    for (index = 0; index < 3; ++index)
        m_CameraPos[index] = 0.0f;
    for (index = 0; index < 9; ++index)
        m_CameraOrient[index] = 0.0f;
}

// FUN_00454bb0. Only the offer dialog is deleted here; the info dialog is not.
GFScriptSequence::~GFScriptSequence()
{
    // Retail leaves DAT_00673350 pointing at a sequence that is deleted while it waits for the
    // server's answer to a group offer (a room change, the end of the sequence); the answer
    // (IClient slot 114, 0x0053e37e) then runs FUN_004557d0 on the freed sequence. The port
    // clears the pointer here when it names this sequence.
    if (GetMissionOfferSequenceRetail() == this)
        SetMissionOfferSequenceRetail(nullptr);
    if (m_Stopped == 0)
        StopPlayback(1);
    delete[] m_Entries;
    m_Entries = nullptr;
    m_DialogTextA.Destroy();
    m_DialogTextB.Destroy();
    if (m_OfferDialog != nullptr)
        delete m_OfferDialog;
    m_OfferDialog = nullptr;
    MallocStrfree(&m_Name);
    std::list<Prop>::iterator propIt = m_Props.begin();
    for (; propIt != m_Props.end(); ++propIt)
    {
        if (propIt->prop != nullptr)
            delete propIt->prop;
        propIt->prop = nullptr;
    }
    m_Props.clear();
    std::list<Character>::iterator charIt = m_Characters.begin();
    for (; charIt != m_Characters.end(); ++charIt)
    {
        if (charIt->character != nullptr)
            delete charIt->character;
        charIt->character = nullptr;
    }
    m_Characters.clear();
}

// FUN_00454e80.
void GFScriptSequence::SetName(char const* inName)
{
    MallocStrfree(&m_Name);
    MallocStrcpy(&m_Name, inName);
}

// FUN_00454eb0. The old file string is not freed. DAT_006799e4 (the Gameflow arrival caption's
// delay) takes the script's duration. No check against +0xb8 (retail: a 0x21st script writes
// past the 0x20 entries -- no caller adds that many).
void GFScriptSequence::AddScript(char const* file, int inKind, Csys const* inFrame,
                                  IScriptEngine* inEngine)
{
    GFScriptEntry& entry = m_Entries[m_Count];
    MallocStrcpy(&entry.m_ScriptFile, file);
    entry.m_Kind = inKind;
    entry.m_Frame = *inFrame;
    IScriptEngine* engine = inEngine;
    // ThornScriptLoad in retail (00454efa); the port refuses a path outside the data folder.
    if (engine == nullptr)
        engine = GFLoadScriptEngine(entry.m_ScriptFile);
    entry.m_Engine = engine;
    // Retail reads the duration through the engine with no test (00454f08..00454f0b), so a
    // script file that did not load faults here. The port leaves the arrival delay alone then;
    // the entry keeps the null engine, which GFScript treats as a script that has ended.
    if (engine != nullptr)
        SetGameflowArrivalDelayMs((unsigned)engine->GetScriptDuration());
    ++m_Count;
}

// FUN_00454f30.
void GFScriptSequence::SetDialog(int inOfferType, int inOfferID, int inOfferKind, FmtStr const& textA,
                                  FmtStr const& textB)
{
    m_OfferType = inOfferType;
    m_OfferID = inOfferID;
    m_OfferKind = inOfferKind;
    m_DialogTextA = textA;
    m_DialogTextB = textB;
}

// FUN_00454f80.
void GFScriptSequence::Play()
{
    RefreshLoadingProgress();
    m_Playing = 1;
    Setup();
    StartEntry(0);
    m_Active = 1;
}

// FUN_00454fb0. The fade is forced on when a location to move to is set and this is the last
// entry. Kind 1 opens the offer dialog (FUN_00455850), kind 4 the info box.
void GFScriptSequence::StartEntry(int index)
{
    RefreshLoadingProgress();
    m_Current = index;
    GFScriptEntry& entry = m_Entries[index];
    entry.Create(m_Room, this);
    m_Entries[m_Current].m_Script->SetMirror(&m_Mirror);

    unsigned char scriptFade = m_Fade;
    if (m_Location != 0 && NextEntryIndex() >= m_Count)
        scriptFade = 1;

    GFScriptEntry& started = m_Entries[m_Current];
    started.m_Script->Start(started.m_Engine, started.m_ScriptFile, m_BindMode, m_Loop, m_OwnScript,
                          m_ApplySpatial, m_Priority, scriptFade, m_Name, m_PropsToRoom,
                          m_SoundsUseFade);

    if (m_Transition != 0 && GFScriptSequenceSkipLatch() && m_Playing != 0 && m_Skippable != 0)
        m_Skip = 1;
    if (m_HoldTime != 0)
        HoldGameflowTime();

    GFScript* const script = m_Entries[m_Current].m_Script;
    if (m_PlayerSaved == 0 && script->HasPlayerActor())
    {
        m_PlayerSaved = 1;
        m_PlayerCsys = script->GetPlayerCsys();
        m_PlayerFloorHeight = script->GetPlayerFloorHeight();
        m_PlayerDeformInstance = script->GetPlayerDeformInstance();
        m_PlayerCharacter = script->GetPlayerCharacter();
    }

    // An offer entry. The entries after it are scanned while they are Accept, Decline, info or
    // taken-offer entries -- Accept and info mark an Accept branch, Decline a Decline branch, a
    // taken offer neither. No branch found (or no entry after it) counts as both.
    if (m_Entries[m_Current].m_Kind == SCRIPT_ENTRY_OFFER)
    {
        unsigned char acceptBranch = 0;
        unsigned char declineBranch = 0;
        int next = m_Current + 1;
        if (next < m_Count)
        {
            for (; next < m_Count; ++next)
            {
                int const nextKind = m_Entries[next].m_Kind;
                if (nextKind == SCRIPT_ENTRY_ACCEPT || nextKind == SCRIPT_ENTRY_INFO)
                    acceptBranch = 1;
                else if (nextKind == SCRIPT_ENTRY_DECLINE)
                    declineBranch = 1;
                else if (nextKind != SCRIPT_ENTRY_OFFER_TAKEN)
                    break;
            }
            if (acceptBranch == 0 && declineBranch == 0)
            {
                acceptBranch = 1;
                declineBranch = 1;
            }
        }
        else
        {
            acceptBranch = 1;
            declineBranch = 1;
        }
        if (m_OfferShown == 0)
        {
            ShowOfferDialog(acceptBranch, declineBranch);
            if (m_Letterbox != 0)
            {
                SetLetterboxTarget(0.0f, 3.0f);
                SetClientMouseCursorDrawFlag(1);
            }
            m_OfferShown = 1;
            m_OfferAnswered = 0;
            m_OfferAccepted = 0;
        }
    }

    // An info entry: the nav map is focused on the place the info text names
    // (FUN_00459ad0; FUN_004a2aa0 with bZone = flag bit 0x20).
    if (m_Entries[m_Current].m_Kind != SCRIPT_ENTRY_INFO || m_InfoShown != 0)
        return;

    unsigned id = 0;
    unsigned char flags = 0;
    if (KnowledgeMapLookupFmtStr(&m_DialogTextB, &id, &flags))
        NavMapRequestFocus(id, (flags & 0x20) != 0 ? 1 : 0);
    m_InfoDialog = static_cast<CNNOfferDialog*>(
        WinFactoryCreate("ScriptSequence_InfoDialog", "NN_OfferDialog", nullptr, nullptr));
    m_InfoDialog->Open(OFFER_DIALOG_INFO, &m_DialogTextB, true, &GFScriptSequence::OnInfoDialogClosed, this);
    if (m_Letterbox != 0)
    {
        SetLetterboxTarget(0.0f, 3.0f);
        SetClientMouseCursorDrawFlag(1);
    }
    m_InfoShown = 1;
    m_InfoClosed = 0;
}

// FUN_00455290. The room ambience / music duck unless a script plays its own: at the fixed rate
// with m_DuckSlow, else by the ducking config (FUN_00428d00 / FUN_00428c50).
void GFScriptSequence::Setup()
{
    RefreshLoadingProgress();
    ICamera* const camera = GetRoomRuntimeCamera(m_Room);
    const float* const transform = reinterpret_cast<const float*>(camera->GetOrientation());
    int index = 0;
    for (index = 0; index < 3; ++index)
        m_CameraPos[index] = transform[9 + index];
    for (index = 0; index < 9; ++index)
        m_CameraOrient[index] = transform[index];
    m_CameraHalfFovX = camera->GetHalfFovXDeg();
    m_CameraZNear = camera->GetZNear();
    m_CameraZFar = camera->GetZFar();

    m_HasAmbient = 0;
    m_HasMusic = 0;
    for (index = 0; index < m_Count; ++index)
    {
        IScriptEngine* const engine = m_Entries[index].m_Engine;
        unsigned char ambient = 0;
        unsigned char music = 0;
        GFScriptCharacterAnimations(engine, true);
        GFScriptFindBackgroundAudio(engine, &ambient, &music);
        GFScriptTouchEntities(engine, true);
        if (ambient != 0)
            m_HasAmbient = 1;
        if (music != 0)
            m_HasMusic = 1;
    }

    RefreshLoadingProgress();
    GetCharacterInfoDB()->FlushQueuedScripts();

    if (m_DuckAmbient != 0 && m_HasAmbient == 0)
    {
        if (m_DuckSlow != 0)
        {
            FadeClientBackgroundAmbient(3, SEQUENCE_DUCK_DB, SEQUENCE_DUCK_RATE);
            SetClientAudioFadeTargetRate(SEQUENCE_DUCK_DB, SEQUENCE_DUCK_RATE);
        }
        else
        {
            FadeClientBackgroundAmbient(3, USE_DUCKING_CONFIG, USE_DUCKING_CONFIG);
            float downBy = 0.0f;
            float downTime = 0.0f;
            GetClientDuckingConfig(&downBy, nullptr, nullptr);
            GetClientDuckingConfig(nullptr, &downTime, nullptr);
            // Target down_by; rate |down_by - current| / down_time, or 1e6 when down_time is not
            // above 0 -- FUN_004569d0's body.
            SetClientAudioFade(downBy, downTime > 0.0f ? downTime : 0.0f);
        }
    }
    if (m_DuckMusic != 0 && m_HasMusic == 0)
    {
        if (m_DuckSlow != 0)
            FadeClientBackgroundMusic(3, SEQUENCE_DUCK_DB, SEQUENCE_DUCK_RATE);
        else
            FadeClientBackgroundMusic(3, USE_DUCKING_CONFIG, USE_DUCKING_CONFIG);
    }
    if (m_Letterbox != 0)
    {
        SetLetterboxTarget(1.0f, 3.0f);
        LockHotspotInput();
        SetClientMouseCursorDrawFlag(0);
    }
    m_Stopped = 0;
}

// FUN_004554c0. Once. Moving to a location (FUN_00558a30 for spaceflight, else FUN_0043ba90
// with audio unless the room is already loaded) skips every restore below it.
void GFScriptSequence::StopPlayback(unsigned char arg)
{
    if (m_Stopped != 0)
        return;
    RefreshLoadingProgress();

    bool moved = false;
    if (m_Location != 0)
    {
        if (m_Location == g_SpaceflightLocationID.m_ID)
        {
            RequestGameflowMissionBriefing();
        }
        else if (IsClientLocationRoomLoaded(m_Location))
        {
            ApplyClientLocationAudio(m_Location);
            QueueClientLocationChange(m_Location, 0.0f, false);
        }
        else
        {
            QueueClientLocationChange(m_Location, 0.0f, true);
        }
        SetFadeImmediate(1.0f);
        HoldGameflowTime();
        moved = true;
    }

    if (m_RestorePlayer != 0 && !moved && m_PlayerSaved != 0)
    {
        // Results unused; the character is not null-tested.
        DALib::g_Deform->SetPosePos(m_PlayerDeformInstance, &m_PlayerCsys.m_Pos);
        DALib::g_Deform->SetPoseOri(m_PlayerDeformInstance, &m_PlayerCsys.m_Orient);
        m_PlayerCharacter->SetFloorHeight(m_PlayerFloorHeight);
    }

    if (m_Letterbox != 0 && !moved)
    {
        SetLetterboxTarget(0.0f, 3.0f);
        UnlockHotspotInput();
        SetClientMouseCursorDrawFlag(1);
        m_Room->RequestCharacterScripts();
    }

    bool const restoreAmbient = m_DuckAmbient != 0 && !moved;
    bool const restoreMusic = m_DuckMusic != 0 && !moved;
    if (restoreAmbient)
    {
        if (m_DuckSlow != 0)
        {
            FadeClientBackgroundAmbient(3, 0.0f, SEQUENCE_DUCK_RATE);
            SetClientAudioFadeTargetRate(0.0f, SEQUENCE_DUCK_RATE);
        }
        else
        {
            FadeClientBackgroundAmbient(3, 0.0f, USE_DUCKING_CONFIG);
            float downTime = 0.0f;
            GetClientDuckingConfig(nullptr, &downTime, nullptr);
            SetClientAudioFade(0.0f, downTime > 0.0f ? downTime : 0.0f);
        }
    }
    if (restoreMusic)
    {
        if (m_DuckSlow != 0)
            FadeClientBackgroundMusic(3, 0.0f, SEQUENCE_DUCK_RATE);
        else
            FadeClientBackgroundMusic(3, 0.0f, USE_DUCKING_CONFIG);
    }

    if (m_RestoreCamera != 0 && !moved)
    {
        CRoomCamera* const camera = GetRoomRuntimeRoomCamera(m_Room);
        Transform transform;
        int index = 0;
        for (index = 0; index < 9; ++index)
            transform.rotation.e[index / 3][index % 3] = m_CameraOrient[index];
        transform.translation.x = m_CameraPos[0];
        transform.translation.y = m_CameraPos[1];
        transform.translation.z = m_CameraPos[2];
        RoomCameraSetTransform(camera, &transform);
        RoomCameraSetHalfFovX(camera, m_CameraHalfFovX);
        RoomCameraSetZNear(camera, m_CameraZNear);
        RoomCameraSetZFar(camera, m_CameraZFar);
    }

    int index = 0;
    for (index = 0; index < m_Count; ++index)
    {
        IScriptEngine* const engine = m_Entries[index].m_Engine;
        GFScriptTouchEntities(engine, false);
        GFScriptCharacterAnimations(engine, false);
    }

    m_Stopped = 1;
    // IServer slot 69; g_Server is not null-tested.
    if (m_RTCID != 0)
        g_Server->RTCDone(GetPlayerConnectionID(), m_RTCID);
    if (m_Callback != nullptr)
        m_Callback(m_CallbackA, m_CallbackB, arg);
}

// FUN_004557d0. Caller: IClient slot 114 (LAB_0053e370) on DAT_00673350.
void GFScriptSequence::OnMissionOfferAnswered()
{
    SetMissionOfferSequenceRetail(nullptr); // DAT_00673350
    if (m_OfferShown == 0)
        return;
    if (m_OfferDialog != nullptr)
        delete m_OfferDialog;
    m_OfferDialog = nullptr;
    if (m_Letterbox != 0)
    {
        SetLetterboxTarget(1.0f, 3.0f);
        SetClientMouseCursorDrawFlag(0);
    }
    m_Entries[m_Current].m_Script->Pause();
    m_OfferShown = 0;
}

// FUN_00455850 (thiscall, RET 8).
void GFScriptSequence::ShowOfferDialog(unsigned char hasAcceptBranch,
                                        unsigned char hasDeclineBranch)
{
    (void)hasAcceptBranch;
    // FUN_0059db20; the result is not null-tested.
    m_OfferDialog = static_cast<CNNOfferDialog*>(
        WinFactoryCreate("ScriptSequence_OfferDialog", "NN_OfferDialog", nullptr, nullptr));

    FmtStr text;
    OfferDialogType type = OFFER_DIALOG_MISSION;
    if (m_OfferType == DIALOG_BRIBE)
    {
        type = OFFER_DIALOG_BRIBE;
        text = m_DialogTextA;
    }
    else if (m_OfferType == DIALOG_RUMOR)
    {
        type = OFFER_DIALOG_RUMOR;
        text = m_DialogTextB;
    }
    else if (m_OfferType == DIALOG_MISSION)
    {
        type = OFFER_DIALOG_MISSION;
        text = m_DialogTextA;
    }
    else if (m_OfferType == DIALOG_INFO)
    {
        type = OFFER_DIALOG_INFO_OFFER;
        text = m_DialogTextA;
    }
    else
    {
        text = m_DialogTextA;
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Invalid offer type %d\n", g_ScriptSequenceFile,
              0x38b, m_OfferType);
    }

    // FUN_004a6630.
    m_OfferDialog->Open(type, &text, hasDeclineBranch == 0, &GFScriptSequence::OnOfferAnswer,
                      this);
}

// LAB_004559b0 (cdecl).
void __cdecl GFScriptSequence::OnOfferAnswer(void* context, int answer)
{
    GFScriptSequence* const seq = static_cast<GFScriptSequence*>(context);
    if (answer == 0)
    {
        // Accept, first answer. A multiplayer group offer (a mission) the server already answered
        // sends nothing; otherwise IServer slot 43 MissionResponse (g_Server not null-tested),
        // and a multiplayer mission offer registers itself in DAT_00673350 first.
        if (seq->m_OfferAnswered == 0)
        {
            seq->m_OfferAnswered = 1;
            seq->m_OfferAccepted = 1;
            if (SinglePlayer() || seq->m_OfferType != DIALOG_MISSION || GetMissionOfferAnsweredRetail() == 0)
            {
                if (!SinglePlayer() && seq->m_OfferType == DIALOG_MISSION)
                    SetMissionOfferSequenceRetail(seq);
                g_Server->MissionResponse((unsigned)seq->m_OfferID,
                                          (unsigned long)seq->m_OfferKind,
                                          seq->m_OfferAccepted != 0, GetPlayerConnectionID());
            }
        }
        // A multiplayer group offer the server has not answered yet stays open (FUN_004557d0
        // closes it later).
        if (!SinglePlayer() && seq->m_OfferType == DIALOG_MISSION && GetMissionOfferAnsweredRetail() == 0)
            return;
    }
    else if (answer == 1)
    {
        // Decline / Close, first answer.
        if (seq->m_OfferAnswered == 0)
        {
            seq->m_OfferAnswered = 1;
            seq->m_OfferAccepted = 0;
            g_Server->MissionResponse((unsigned)seq->m_OfferID,
                                      (unsigned long)seq->m_OfferKind, false,
                                      GetPlayerConnectionID());
        }
    }
    else
    {
        return;
    }

    if (seq->m_OfferShown == 0)
        return;
    if (seq->m_OfferDialog != nullptr)
        delete seq->m_OfferDialog;
    seq->m_OfferDialog = nullptr;
    if (seq->m_Letterbox != 0)
    {
        SetLetterboxTarget(1.0f, 3.0f);
        SetClientMouseCursorDrawFlag(0);
    }
    seq->m_Entries[seq->m_Current].m_Script->Pause();
    seq->m_OfferShown = 0;
}

// LAB_00455b10 (cdecl). Answer is not read.
void __cdecl GFScriptSequence::OnInfoDialogClosed(void* context, int answer)
{
    (void)answer;
    GFScriptSequence* const seq = static_cast<GFScriptSequence*>(context);
    seq->m_InfoClosed = 1;
    if (seq->m_InfoShown == 0)
        return;
    if (seq->m_InfoDialog != nullptr)
        delete seq->m_InfoDialog;
    seq->m_InfoDialog = nullptr;
    if (seq->m_Letterbox != 0)
    {
        SetLetterboxTarget(1.0f, 3.0f);
        SetClientMouseCursorDrawFlag(0);
    }
    seq->m_Entries[seq->m_Current].m_Script->Pause();
    seq->m_InfoShown = 0;
}

// FUN_00455b80. A null name is "".
void GFScriptSequence::AddProp(CObjectProp* prop, char const* propName)
{
    Prop entry;
    entry.prop = prop;
    entry.name = TextOrEmpty(propName);
    m_Props.push_back(entry);
}

// FUN_00455ca0.
void GFScriptSequence::ClearProps()
{
    std::list<Prop>::iterator it = m_Props.begin();
    for (; it != m_Props.end(); ++it)
    {
        if (it->prop != nullptr)
            delete it->prop;
        it->prop = nullptr;
    }
    m_Props.clear();
}

// FUN_00455d20. The props are not null-tested.
void GFScriptSequence::SetPropDetached(InstanceIndex instance, unsigned char detached)
{
    std::list<Prop>::iterator it = m_Props.begin();
    for (; it != m_Props.end(); ++it)
    {
        if (it->prop->GetEngineInstance() == instance)
        {
            it->prop->m_Detached = detached;
            return;
        }
    }
}

// FUN_00455d70. FUN_00455b80's body on the +0x124 list.
void GFScriptSequence::AddCharacter(CCharacterObject* character, char const* charName)
{
    Character entry;
    entry.character = character;
    entry.name = TextOrEmpty(charName);
    m_Characters.push_back(entry);
}

// FUN_00455ed0. A node with null string storage reads as "".
CCharacterObject* GFScriptSequence::FindCharacter(char const* charName) const
{
    if (charName == nullptr)
        return nullptr;
    std::list<Character>::const_iterator it = m_Characters.begin();
    for (; it != m_Characters.end(); ++it)
    {
        if (_stricmp(it->name.c_str(), charName) == 0)
            return it->character;
    }
    return nullptr;
}

// FUN_00455f50.
int GFScriptSequence::FindNextOfKinds(int const* kinds, int kindCount) const
{
    int const span = m_Count - m_Current - 1;
    int offset = 1;
    if (span < 1)
        return span + 1;
    for (offset = 1; offset <= span; ++offset)
    {
        int const kind = m_Entries[m_Current + offset].m_Kind;
        int kindIndex = 0;
        for (kindIndex = 0; kindIndex < kindCount; ++kindIndex)
        {
            if (kind == kinds[kindIndex])
                return offset;
        }
    }
    return span + 1;
}

// FUN_00455fc0. A traffic entry and every unlisted kind repeat the current entry.
int GFScriptSequence::NextEntryIndex() const
{
    int const kind = m_Entries[m_Current].m_Kind;
    int step = 0;
    if (kind == SCRIPT_ENTRY_PLAIN)
        return m_Current + 1;
    if (kind == SCRIPT_ENTRY_OFFER)
    {
        if (m_OfferAnswered != 0)
        {
            if (m_OfferAccepted != 0)
            {
                // A multiplayer group offer (a mission) waits for the server's answer
                // (DAT_00673348), then follows the Accept branch when this player is the acceptor
                // (DAT_0067334c) and the taken-offer branch otherwise.
                if (!SinglePlayer() && m_OfferType == DIALOG_MISSION)
                {
                    if (GetMissionOfferAnsweredRetail() != 0)
                    {
                        if (GetMissionOfferAcceptorIDRetail() == GetPlayerConnectionID())
                        {
                            int const kinds[3] = {SCRIPT_ENTRY_PLAIN, SCRIPT_ENTRY_ACCEPT, SCRIPT_ENTRY_INFO};
                            step = FindNextOfKinds(kinds, 3);
                        }
                        else
                        {
                            int const kinds[2] = {SCRIPT_ENTRY_PLAIN, SCRIPT_ENTRY_OFFER_TAKEN};
                            step = FindNextOfKinds(kinds, 2);
                        }
                    }
                }
                else
                {
                    int const kinds[3] = {SCRIPT_ENTRY_PLAIN, SCRIPT_ENTRY_ACCEPT, SCRIPT_ENTRY_INFO};
                    step = FindNextOfKinds(kinds, 3);
                }
            }
            else
            {
                int const kinds[2] = {SCRIPT_ENTRY_PLAIN, SCRIPT_ENTRY_DECLINE};
                step = FindNextOfKinds(kinds, 2);
            }
        }
    }
    else if (kind == SCRIPT_ENTRY_ACCEPT)
    {
        int const kinds[3] = {SCRIPT_ENTRY_PLAIN, SCRIPT_ENTRY_ACCEPT, SCRIPT_ENTRY_INFO};
        step = FindNextOfKinds(kinds, 3);
    }
    else if (kind == SCRIPT_ENTRY_DECLINE)
    {
        int const kinds[2] = {SCRIPT_ENTRY_PLAIN, SCRIPT_ENTRY_DECLINE};
        step = FindNextOfKinds(kinds, 2);
    }
    else if (kind == SCRIPT_ENTRY_INFO)
    {
        if (m_InfoClosed != 0)
        {
            int const kinds[3] = {SCRIPT_ENTRY_PLAIN, SCRIPT_ENTRY_ACCEPT, SCRIPT_ENTRY_INFO};
            step = FindNextOfKinds(kinds, 3);
        }
    }
    else if (kind == SCRIPT_ENTRY_OFFER_TAKEN)
    {
        int const kinds[2] = {SCRIPT_ENTRY_PLAIN, SCRIPT_ENTRY_OFFER_TAKEN};
        step = FindNextOfKinds(kinds, 2);
    }
    return m_Current + step;
}

// FUN_00456150. While skipping, each script is run out and the next started; an offer or info
// entry ends the skip.
bool GFScriptSequence::Update(int ms)
{
    if (m_Playing == 0)
        return false;
    if (m_Active == 0)
        return true;

    bool done = false;
    if (m_Skip != 0)
    {
        while (m_Skip != 0)
        {
            if (done)
                break;
            m_Entries[m_Current].m_Script->Pause();
            m_Entries[m_Current].m_Script->Update(0);
            if (m_Entries[m_Current].m_Script != nullptr)
                m_Entries[m_Current].m_Script->Teardown();
            done = false;
            m_Current = NextEntryIndex();
            if (m_Current >= m_Count)
            {
                m_Current = -1;
                done = true;
            }
            if (done)
                continue;

            int const kind = m_Entries[m_Current].m_Kind;
            if (kind == SCRIPT_ENTRY_OFFER || kind == SCRIPT_ENTRY_INFO)
                m_Skip = 0;
            StartEntry(m_Current);
        }
    }

    if (!done)
    {
        if (!m_Entries[m_Current].m_Script->Update(ms))
            return m_Active == 0;
        if (m_Entries[m_Current].m_Script != nullptr)
            m_Entries[m_Current].m_Script->Teardown();
        int const next = NextEntryIndex();
        m_Current = next;
        if (next < m_Count)
        {
            StartEntry(next);
            return m_Active == 0;
        }
        m_Current = -1;
    }

    StopPlayback(0);
    m_Current = -1;
    m_Active = 0;
    return m_Active == 0;
}

// FUN_004562e0.
void GFScriptSequence::RestartCurrent()
{
    m_Entries[m_Current].m_Script->Restart();
    m_Playing = 1;
}

// FUN_00456300.
void GFScriptSequence::AdvanceCurrent(float scale)
{
    if (m_Playing == 0)
        return;
    m_Entries[m_Current].m_Script->Advance(scale);
}

// =========================================================================================
// CGFScriptManager
// =========================================================================================

// FUN_00456540. operator new(0x13c); the entries are one operator new(0x804) array.
GFScriptSequence* CGFScriptManager::CreateSequence(CRoomRuntime* room, unsigned char findable)
{
    GFScriptSequence* const sequence = new GFScriptSequence();
    sequence->m_Entries = new GFScriptEntry[0x20];
    sequence->m_Capacity = 0x20;
    sequence->m_Count = 0;
    sequence->m_Room = room;
    sequence->m_Findable = findable;
    m_Sequences.push_back(sequence);
    return sequence;
}

// FUN_00456650. TickClientAudioFade is FUN_00456a40 (the Gf fade); RefreshSound is identity
// slot 21.
void CGFScriptManager::Update(int ms)
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    while (it != m_Sequences.end())
    {
        GFScriptSequence* const sequence = *it;
        if (sequence->Update(ms))
        {
            delete sequence;
            it = m_Sequences.erase(it);
        }
        else
        {
            ++it;
        }
    }

    float const seconds = (float)((double)ms * 0.001);
    if (!TickClientAudioFade(seconds))
        return;
    for (it = m_Sequences.begin(); it != m_Sequences.end(); ++it)
    {
        GFScriptSequence* const sequence = *it;
        if (sequence->m_SoundsUseFade == 0)
            continue;
        if (sequence->m_Current == -1)
            continue;
        GFScript* const script = sequence->m_Entries[sequence->m_Current].m_Script;
        if (script == nullptr)
            continue;
        int index = 0;
        for (index = 0; index < script->GetSpawnedCount(); ++index)
        {
            if (script->GetSpawned()[index] != nullptr)
                script->GetSpawned()[index]->RefreshSound();
        }
    }
}

// FUN_00456740. No -1 test on Current: a playing sequence has one.
void CGFScriptManager::DrawEffects(CRoomRuntime* room, ICamera* camera)
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    for (; it != m_Sequences.end(); ++it)
    {
        GFScriptSequence* const sequence = *it;
        if (sequence->m_Room != room)
            continue;
        if (sequence->m_Playing == 0)
            continue;
        sequence->m_Entries[sequence->m_Current].m_Script->DrawEffects(camera);
    }
}

// FUN_00456790. MatchesEntity is FUN_00450070.
CThornComponent* CGFScriptManager::FindCreatedEntity(int type, char const* entityName)
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    for (; it != m_Sequences.end(); ++it)
    {
        GFScriptSequence* const sequence = *it;
        if (sequence->m_Findable == 0)
            continue;
        if (sequence->m_Current == -1)
            continue;
        GFScript* const script = sequence->m_Entries[sequence->m_Current].m_Script;
        if (script == nullptr)
            continue;
        int index = 0;
        for (index = 0; index < script->GetSpawnedCount(); ++index)
        {
            CThornComponent* const object = script->GetSpawned()[index];
            if (object == nullptr)
                continue;
            if (object->MatchesEntity(type, entityName))
                return object;
        }
    }
    return nullptr;
}

// LAB_00456840. NNArrivalTextHurry is FUN_0045b3c0.
bool CGFScriptManager::OnEvent(unsigned msgID)
{
    if (msgID != USER_CANCEL)
        return false;
    bool any = false;
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    for (; it != m_Sequences.end(); ++it)
    {
        GFScriptSequence* const sequence = *it;
        if (sequence->m_Letterbox == 0)
            continue;
        if (sequence->m_Playing != 0 && sequence->m_Skippable != 0)
            sequence->m_Skip = 1;
        any = true;
    }
    if (!any)
        return false;
    NNArrivalTextHurry();
    return true;
}

// FUN_004568a0.
bool CGFScriptManager::CanSkipAll() const
{
    std::list<GFScriptSequence*>::const_iterator it = m_Sequences.begin();
    for (; it != m_Sequences.end(); ++it)
    {
        if ((*it)->m_Letterbox != 0 && (*it)->m_Skippable == 0)
            return false;
    }
    return true;
}

// FUN_004568d0.
void CGFScriptManager::DestroySequence(GFScriptSequence* sequence)
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    for (; it != m_Sequences.end(); ++it)
    {
        if (*it != sequence)
            continue;

        if (sequence != nullptr)
            delete sequence;
        m_Sequences.erase(it);
        return;
    }
}

// FUN_004563d0. Retail's second erase pass and the head free are the std::list destructor;
// FUN_00576010 is ~CEventHandler.
CGFScriptManager::~CGFScriptManager()
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    while (it != m_Sequences.end())
    {
        if (*it != nullptr)
            delete *it;
        it = m_Sequences.erase(it);
    }
}

// FUN_00456930.
void CGFScriptManager::DestroyAll()
{
    std::list<GFScriptSequence*>::iterator it = m_Sequences.begin();
    while (it != m_Sequences.end())
    {
        if (*it != nullptr)
            delete *it;
        it = m_Sequences.erase(it);
    }
}

// FUN_004564d0 -- FUN_005760d0(0xf) on the handler face.
void CGFScriptManager::RegisterEvents()
{
    RegisterEvent(USER_CANCEL);
}

// FUN_004564e0 -- FUN_00456930's body, then FUN_005760f0(0xf).
void CGFScriptManager::Shutdown()
{
    DestroyAll();
    UnregisterEvent(USER_CANCEL);
}
