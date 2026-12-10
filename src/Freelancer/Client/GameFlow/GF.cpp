// The GF state of the client main loop (being docked at a base) and the Support-file functions
// it drives: entering and leaving a base, the base frame and its tick, mouse tracking over room
// hotspots. The class is declared in GF.h.
//
// Retail: freelancer.exe, Client\gf\Gameflow.cpp and Client\supt\Support.cpp.

#include "GF.h"

#include "CharacterInfoDB.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Core/Player.h"
#include "Common/CliArch.h"
#include "Core/FrameTick.h"
#include "Core/RenderMgr.h"
#include "Core/ClientState.h"
#include "Interface/EventHandler.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Space/Effects/FlashLight.h"
#include "CharacterObject.h"
#include "Hotspot.h"
#include "GameFlow/Thorn/Script.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Mouse.h"
#include "Interface/LoadingScreen.h"
#include "Core/MainCommandHandler.h"
#include "Common/Audio/ClientSoundArch.h"
#include "LocationController.h"
#include "NeuroNet/NNArrivalText.h"
#include "NeuroNet/NNModal.h"
#include "RoomCamera.h"
#include "RoomControl.h"
#include "Common/Audio/SoundConfig.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"

#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/FLIDMaker.h"

#include <math.h>
#include <stddef.h>
#include <windows.h>

// This file's static initializers run before Win3D.cpp's, and the mouse depends on it: the hotspot
// handler below registers before the Win3D input handler, and the event system calls the
// handlers of one id in reverse registration order, so Win3D sees every mouse event first and a
// click on a window never reaches a room hotspot. MSVC orders the user segment by link order,
// which would put win3d.obj first and let a character's hotspot take clicks through the NeuroNet
// windows; init_seg(lib) runs this file ahead of every user initializer. Nothing constructed here
// reads another file's dynamic initializer: the HUD registry is a pointer allocated on first
// insert (EnsureHUDCmdRegistry), CGF only stamps its vptr, the instance cache fills constants.
#pragma warning(push)
#pragma warning(disable : 4073) // initializers put in library initialization area
#pragma init_seg(lib)
#pragma warning(pop)

// Types and helpers local to this file.
namespace
{
    // File-local shorthand for FLIDMaker::ID_VALUE_MASK, the value bits of an id.
    constexpr unsigned ID_VALUE_MASK = FLIDMaker::ID_VALUE_MASK;

    char const g_GameflowCpp[] = "E:\\FL\\Scratch\\Source\\Client\\gf\\Gameflow.cpp";
    char const g_SupportCpp[] = "E:\\FL\\Scratch\\Source\\Client\\supt\\Support.cpp";

    // ------------------------------------------------------------------------------------
    // supt\Support.cpp globals.
    // ------------------------------------------------------------------------------------
    // the base frame answers CLIENT_STATE_MISSION_BRIEFING
    bool g_GameflowMissionBriefing = false;
    // the base frame answers CLIENT_STATE_LAUNCHING, once
    bool g_GameflowStateFive = false;
    float g_GameflowMsRemainder = 0.0f;        // the tick's sub-millisecond rest
    // The arrival caption's delay in milliseconds. Zeroed by EnterGameflowBase before it is read
    // there; its only other writer is GFScriptSequence::AddScript (SetGameflowArrivalDelayMs).
    unsigned g_GameflowArrivalDelayMs = 0;
    unsigned g_GameflowHoldUntilFrame = 0;

    // The last cursor point the tracking saw.
    int g_HotspotLastCursor[2] = {0, 0};
    bool g_HotspotTracking = false;
    CHotspot* g_HoveredHotspot = nullptr;
    int g_HotspotInputLock = 0;

    // Stored by SetGameflowLocationBase; the MissionBriefing state's update reads it.
    unsigned g_GameflowLocationBase = 0;

    // The shared first half of TrackHotspotMouseMove and TrackHotspotMouseButton, and
    // RefreshHoveredHotspot's body: finds the hotspot under point and moves the hover to it --
    // the old one gets Hovered = 0 and a leave, the new one Hovered = 1 and an enter, both with
    // point.
    void MoveHotspotHover(int const* point)
    {
        CHotspot* hit = nullptr;
        FindHotspotAt(point, &hit);
        if (hit == g_HoveredHotspot)
            return;
        if (g_HoveredHotspot != nullptr)
        {
            g_HoveredHotspot->Hovered = 0;
            g_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, point);
        }
        g_HoveredHotspot = hit;
        if (hit != nullptr)
        {
            hit->Hovered = 1;
            g_HoveredHotspot->SendEvent(HOTSPOT_EVENT_ENTER, point);
        }
    }

    // A packed mouse lParam into {low word, high word}, both zero-extended.
    // Retail: 0x00558d80
    void UnpackCursorPoint(int* out, unsigned long packed)
    {
        out[0] = (int)(packed & 0xffff);
        out[1] = (int)(packed >> 16);
    }

    // The tracking for a mouse move. Locked -> false. Otherwise record
    // point, move the hover, and answer whether something is hovered.
    // Retail: 0x00558e00
    bool TrackHotspotMouseMove(int const* point)
    {
        if (g_HotspotInputLock != 0)
            return false;
        g_HotspotTracking = true;
        g_HotspotLastCursor[0] = point[0];
        g_HotspotLastCursor[1] = point[1];
        MoveHotspotHover(point);
        return g_HoveredHotspot != nullptr;
    }

    // The tracking for a mouse button message. As TrackHotspotMouseMove, then the hovered
    // hotspot (if any) gets HOTSPOT_EVENT_CLICK for WM_LBUTTONDOWN and -1 (which SendEvent
    // ignores) for anything else; true when there was a hovered hotspot.
    // Retail: 0x00558ed0
    bool TrackHotspotMouseButton(unsigned message, int const* point)
    {
        if (g_HotspotInputLock != 0)
            return false;
        g_HotspotTracking = true;
        g_HotspotLastCursor[0] = point[0];
        g_HotspotLastCursor[1] = point[1];
        MoveHotspotHover(point);
        int event = -1;
        if (message == WM_LBUTTONDOWN)
            event = HOTSPOT_EVENT_CLICK;
        if (g_HoveredHotspot == nullptr)
            return false;
        g_HoveredHotspot->SendEvent(event, point);
        return true;
    }

    // Once a frame from TickGameflow: while tracking and not locked, re-test the last cursor
    // point (the room may have moved under a still mouse).
    // Retail: 0x00558f80
    void RefreshHoveredHotspot()
    {
        if (!g_HotspotTracking)
            return;
        if (g_HotspotInputLock != 0)
            return;
        g_HotspotTracking = true;
        MoveHotspotHover(g_HotspotLastCursor);
    }

    // The Support file's event handler for USER_MOVE and USER_BUTTON0.
    class CGameflowHotspotHandler : public CEventHandler
    {
    public:
        // Retail: 0x00559050
        CGameflowHotspotHandler()
        {
            static unsigned const IDS[2] = {USER_MOVE, USER_BUTTON0};
            for (unsigned index = 0; index < 2; ++index)
                RegisterEvent(IDS[index]);
        }

        // Retail: 0x005590c0
        bool OnEvent(unsigned msgID) override
        {
            int point[2] = {0, 0};
            int wheel = 0;
            GetClientSoftwareCursor(&point[0], &point[1], &wheel);

            if (msgID == USER_MOVE)
                return OnMove(point);
            if (msgID == USER_BUTTON0)
                return OnButton(point);
            return false;
        }

    private:
        // USER_MOVE.
        bool OnMove(int const* point)
        {
            bool hovering = false;
            if (g_HotspotInputLock == 0)
            {
                g_HotspotLastCursor[0] = point[0];
                g_HotspotLastCursor[1] = point[1];
                g_HotspotTracking = true;
                MoveHotspotHover(point);
                hovering = g_HoveredHotspot != nullptr;
                if (hovering)
                    return true;
            }
            // A hovered hotspot (only possible here when locked) gets a leave with point {0, 0}.
            g_HotspotTracking = false;
            if (g_HoveredHotspot != nullptr)
            {
                int const zero[2] = {0, 0};
                g_HoveredHotspot->Hovered = 0;
                g_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, zero);
            }
            g_HoveredHotspot = nullptr;
            return hovering;
        }

        // USER_BUTTON0.
        bool OnButton(int const* point)
        {
            // Only a button-down record, and not while locked.
            if (HUDCommandRecord()->KeyDown == 0)
                return false;
            if (g_HotspotInputLock != 0)
                return false;
            g_HotspotLastCursor[0] = point[0];
            g_HotspotLastCursor[1] = point[1];
            g_HotspotTracking = true;
            CHotspot* hit = nullptr;
            FindHotspotAt(point, &hit);
            if (hit != g_HoveredHotspot)
            {
                if (g_HoveredHotspot != nullptr)
                {
                    g_HoveredHotspot->Hovered = 0;
                    g_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, point);
                }
                g_HoveredHotspot = hit;
                if (hit == nullptr)
                    return false;
                hit->Hovered = 1;
                g_HoveredHotspot->SendEvent(HOTSPOT_EVENT_ENTER, point);
            }
            if (g_HoveredHotspot == nullptr)
                return false;
            g_HoveredHotspot->SendEvent(HOTSPOT_EVENT_CLICK, point);
            return true;
        }
    };

    CGameflowHotspotHandler g_GameflowHotspotHandler;

    // The base's world tick.
    // Retail: 0x00558ac0
    void TickGameflow(double deltaSeconds)
    {
        // Whole milliseconds are floor(sum * 1000.0) of the unrounded sum; the rest is the sum
        // rounded to float, less ms * 0.001.
        double const sum = (double)g_GameflowMsRemainder + deltaSeconds;
        float const sumAsFloat = (float)sum;
        double const milliseconds = floor(sum * 1000.0);
        g_GameflowMsRemainder =
            (float)((double)sumAsFloat - milliseconds * 0.001);
        g_GFScriptManager.Update((int)milliseconds);

        float const dt = (float)deltaSeconds;
        TickClientLocationController(dt);

        // Update for every room object whose NoUpdate is clear.
        std::list<CRoomObject*>& objects = GetRoomObjectList();
        for (std::list<CRoomObject*>::iterator it = objects.begin(); it != objects.end(); ++it)
        {
            CRoomObject* const object = *it;
            if (object->NoUpdate == 0)
                object->Update(deltaSeconds);
        }

        // The letterbox update for the room camera (the twin of the one the space camera uses).
        CRoomCamera::UpdateLetterbox(
            static_cast<CRoomCamera*>(GetClientRoomCamera()), dt);
        UpdateFade(dt);
        RefreshHoveredHotspot();

        // With the letterbox and the fade all exactly 0.0 (x87 equality: a NaN does not pass), a
        // current room runtime whose camera is not moving, and the software cursor not drawn:
        // draw it again.
        if (!(GetLetterboxTarget() == 0.0f))
            return;
        if (!(GetLetterboxAmount() == 0.0f))
            return;
        if (!(GetFadeTarget() == 0.0f))
            return;
        if (!(GetFadeLevel() == 0.0f))
            return;
        CRoomRuntime* const runtime = GetClientCurrentLocationRuntime();
        if (runtime == nullptr)
            return;
        if (runtime->IsCameraMoving() != 0)
            return;
        if (GetClientMouseCursorDrawFlag() != 0)
            return;
        SetClientMouseCursorDrawFlag(1);
    }

    // The base frame: tick, draw, sound, and the next state code.
    // Retail: 0x00558c10
    int UpdateGameflowBaseFrame()
    {
        // Zeroed while the frame counter has not passed g_GameflowHoldUntilFrame (unsigned).
        double dt = GetClientFrameTimeCapped();
        if (!(GetClientFrameCount() > g_GameflowHoldUntilFrame))
            dt = 0.0;

        // While the local server tick is held, only the hover is dropped.
        if (!ShouldSkipLocalServerTick())
        {
            TickGameflow(dt);
            TickMaterialAnimationPlayback((float)dt);
        }
        else
        {
            ReleaseHoveredHotspot();
        }

        if (BeginClientRenderFrame())
        {
            Win3DSetViewport(nullptr, g_SupportCpp, 0x222);
            Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH);
            DrawClientLocation();
            ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);
            Win3DSetDepthFunc(4);
            Win3DDrawAll();
            if (!IsClientServerTickPaused())
                DrawFade(GetClientRoomCamera());
            EndClientRenderScene();
            PresentClientRenderFrame();
        }

        CLoadingScreen::Reset();

        SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);
        TickClientSoundMixer(GetClientRoomCamera(), (float)dt);

        // The original also answers CLIENT_STATE_QUIT on a flag that nothing sets; that test is
        // left out.
        int result = CLIENT_STATE_STAY;
        if (g_GameflowMissionBriefing)
            result = CLIENT_STATE_MISSION_BRIEFING;
        if (g_GameflowStateFive)
        {
            g_GameflowStateFive = false;
            result = CLIENT_STATE_LAUNCHING;
        }
        return result;
    }

    // The GF state object: the client state while docked at a base.
    struct CGF : public IEnvironment  // retail: GF
    {
        bool OnKeyMessage(unsigned a, unsigned message, unsigned b, unsigned c) override;
        bool Slot01(unsigned a, unsigned b, unsigned c) override;
        bool OnMouseMove(unsigned a, unsigned b, unsigned long packed) override;
        bool OnMouseButton(unsigned a, unsigned message, unsigned b, unsigned long packed) override;
        bool Slot04(unsigned a, unsigned b, unsigned c) override;
        void Slot05() override;
        void Slot06(unsigned a) override;
        int GetEnvironmentType() override;
        void PreInit() override;
        void Shutdown() override;
        void Slot10() override;
        void Resize(int width, int height) override;
        bool Init(int param) override;
        void Destroy() override;
        int Update(float deltaSeconds) override;

    private:
        // All three start at 0.
        unsigned char m_FirstFramePending = 0;
        unsigned char m_BaseEntered = 0;
        unsigned char m_FromIntro = 0;
    };

    // A key message. With the "CTID" window up it is consumed at once. Every arm of the
    // original's switch on the message ends in the two GetKeyState calls, their results
    // dropped, and true.
    // Retail: 0x00437150
    bool CGF::OnKeyMessage(unsigned a, unsigned message, unsigned b, unsigned c)
    {
        (void)a;
        (void)message;
        (void)b;
        (void)c;
        if (Win3DFindByName("CTID") != nullptr)
            return true;
        GetKeyState(VK_SHIFT);
        GetKeyState(VK_CONTROL);
        return true;
    }

    // Always false.
    // Retail: 0x004371e0
    bool CGF::Slot01(unsigned a, unsigned b, unsigned c)
    {
        (void)a;
        (void)b;
        (void)c;
        return false;
    }

    // A mouse move: true whatever TrackHotspotMouseMove said.
    // Retail: 0x00437200
    bool CGF::OnMouseMove(unsigned a, unsigned b, unsigned long packed)
    {
        (void)a;
        (void)b;
        int point[2] = {0, 0};
        UnpackCursorPoint(point, packed);
        TrackHotspotMouseMove(point);
        return true;
    }

    // A mouse button: TrackHotspotMouseButton is the answer.
    // Retail: 0x00437230
    bool CGF::OnMouseButton(unsigned a, unsigned message, unsigned b, unsigned long packed)
    {
        (void)a;
        (void)b;
        int point[2] = {0, 0};
        UnpackCursorPoint(point, packed);
        return TrackHotspotMouseButton(message, point);
    }

    // Always true; the MissionBriefing state has the same body.
    // Retail: 0x0043d160
    bool CGF::Slot04(unsigned a, unsigned b, unsigned c)
    {
        (void)a;
        (void)b;
        (void)c;
        return true;
    }

    // Retail: 0x00437260
    void CGF::Slot05()
    {
        ReleaseHoveredHotspot();
    }

    // Empty; the original shares the body with IDPMsgHandler::OnAddHost.
    // Retail: 0x0053e4a0
    void CGF::Slot06(unsigned a)
    {
        (void)a;
    }

    // The environment type the client and the sound frame read (CIntroFocus answers
    // ENVIRONMENT_INTRO).
    // Retail: 0x0051ca40
    int CGF::GetEnvironmentType()
    {
        return ENVIRONMENT_GAMEFLOW;
    }

    // Retail: 0x00437270
    void CGF::PreInit()
    {
        InitGameflowData();
        m_FirstFramePending = 0;
        m_BaseEntered = 0;
    }

    // Retail: 0x00437290
    void CGF::Shutdown()
    {
        ShutdownGameflow();
    }

    // Empty. The state machine calls it for CLIENT_STATE_DOCKED.
    // Retail: 0x00401e90
    void CGF::Slot10()
    {
    }

    // ResetGameflowRoomLetterbox, which takes neither size.
    // Retail: 0x00437400
    void CGF::Resize(int width, int height)
    {
        (void)width;
        (void)height;
        ResetGameflowRoomLetterbox();
    }

    // Retail: 0x004372a0
    bool CGF::Init(int param)
    {
        // Only the argument's low byte is read (the state machine passes an int whose low byte
        // it set).
        m_FirstFramePending = 1;
        m_BaseEntered = 0;
        m_FromIntro = (unsigned char)param;
        return true;
    }

    // Retail: 0x004372c0
    void CGF::Destroy()
    {
        LeaveGameflowBase();
        NNSystemShutdown();
        m_FirstFramePending = 0;
    }

    // Retail: 0x004372e0
    int CGF::Update(float deltaSeconds)
    {
        // The argument is not read.
        (void)deltaSeconds;
        CGF* const state = this;
        if (state->m_FirstFramePending == 1)
        {
            // The first frame enters the base.
            state->m_FirstFramePending = 0;
            RefreshLoadingProgress();
            // The NN system (NN_MainButton and the voice init).
            NNSystemInit(true);
            RefreshLoadingProgress();

            unsigned const base = GetPlayerBaseID();
            unsigned location = GetPlayerLocationID();
            if (!SinglePlayer() && location != 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid non-empty location %d in multiplayer\n",
                      g_GameflowCpp, 0xa7, location);
                location = 0;
            }
            // A location that is no room of any base gives way to the base's start room.
            if (location != 0 && LookupClientLocationRoom(location) == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Location 0x%08x of the player is no room of any base; "
                      "the start room of base 0x%08x is used\n",
                      g_GameflowCpp, __LINE__, location, base);
                location = 0;
            }
            if ((base & ID_VALUE_MASK) != 0)
                EnterGameflowBase(base, location, state->m_FromIntro != 0);
            RefreshLoadingProgress();
            state->m_BaseEntered = 1;
            if (!SinglePlayer() && !ClientQuitRequested())
            {
                ChatShowMsgWin(true);
            }
            RefreshLoadingProgress();
        }

        if (!ClientQuitRequested() && state->m_BaseEntered == 1)
            return UpdateGameflowBaseFrame();

        // A black frame: cleared outside the scene, then the scene with the Win3D roots unless
        // the client is quitting.
        unsigned char const black[4] = {0, 0, 0, 0xff};
        ClearWin3DBuffersToColor(black);
        if (BeginClientRenderFrame())
        {
            if (!ClientQuitRequested())
                Win3DDrawAll();
            EndClientRenderScene();
            PresentClientRenderFrame();
        }
        CLoadingScreen::Reset();
        return CLIENT_STATE_STAY;
    }

    // The GF state object GetGameflowState returns.
    CGF g_Gameflow;

    // See ResetEngineInstanceCache in GF.h.
    struct EngineInstanceCache
    {
        // Retail: 0x00434920
        EngineInstanceCache()
        {
            for (int index = 0; index < 0x100; ++index)
            {
                Handles[index] = INVALID_ARCHETYPE_INDEX;
                Entries[index] = nullptr;
            }
            Count = 0;
        }

        // Reset on this table.
        // Retail: 0x00434950
        ~EngineInstanceCache()
        {
            Reset();
        }

        // Count is re-read after every release; the handle goes to ReleaseHandle without a -1
        // test.
        // Retail: 0x004348b0
        void Reset()
        {
            for (int index = 0; index < Count; ++index)
            {
                Archetype::ReleaseMaterialEntrySlot(&Entries[index]);
                DALib::g_Engine->ReleaseHandle(Handles[index]);
            }
            for (int index = 0; index < 0x100; ++index)
            {
                Handles[index] = INVALID_ARCHETYPE_INDEX;
                Entries[index] = nullptr;
            }
            Count = 0;
        }

        ArchetypeIndex Handles[0x100];
        Archetype::CliMaterialEntry* Entries[0x100];
        int Count;
    };

    EngineInstanceCache g_EngineInstanceCache;
} // namespace

void ResetEngineInstanceCache()
{
    g_EngineInstanceCache.Reset();
}

// Retail: 0x00437420
IEnvironment* GetGameflowState()
{
    return &g_Gameflow;
}

// Retail: 0x00558850
void InitGameflowData()
{
    // The original first calls an empty function here.
    BuildClientLocationMaps();
    LoadCharacterInfo();
    PreloadCharacterScripts();
}

// Retail: 0x00558870
bool ShutdownGameflow()
{
    CharacterInfoDB::Shutdown();
    ClearClientLocationMaps();
    ClearRoomObjectList();
    ResetEngineInstanceCache();
    return ReportLeakedHotspots();
}

// Retail: 0x005588a0
bool EnterGameflowBase(unsigned baseID, unsigned locationID, bool fromIntro)
{
    LoadingScreenStart();
    ResetClientLocationController();
    SetClientLocationInTransition();
    g_GameflowArrivalDelayMs = 0;
    SetPlayerBaseID(baseID);
    SetPlayerLocationID(locationID);
    SetGameflowLocationBase(baseID);
    LoadFlashlightTextures();
    PreloadClientSoundArchesByCategory(2);
    RefreshLoadingProgress();
    SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);
    RefreshLoadingProgress();
    SetFadeImmediate(1.0f);
    SetFadeTarget(0.0f, static_cast<float>(1.0 / static_cast<double>(GetFadeDuration())));
    RefreshLoadingProgress();
    ResetHotspotTracking();
    MouseSetCursor("arrow", false);
    RefreshLoadingProgress();
    g_GFScriptManager.RegisterEvents();
    g_GameflowMsRemainder = 0.0f;
    RefreshLoadingProgress();
    g_GameflowMissionBriefing = false;
    g_GameflowStateFive = false;
    RoomControlSetLandingPending(fromIntro ? 0 : 1);
    // The LocationController's keep-audio flag, which the next ApplyClientLocationAudio reads
    // and clears.
    SetClientLocationKeepAudio();
    RefreshLoadingProgress();

    if (locationID == 0)
    {
        EnterClientLocationBase(baseID);
    }
    else
    {
        SetClientLocationBase(baseID);
        ApplyClientLocationAudio(locationID);
        ChangeClientLocation(locationID);
    }
    RefreshLoadingProgress();

    // The arrival caption, unless the room runtime's start script has run or the base was
    // entered from the intro. A runtime without a landing script zeroes the delay first.
    CRoomRuntime* const runtime = GetClientCurrentLocationRuntime();
    bool const showCaption = !fromIntro;
    if ((runtime == nullptr || runtime->HasStartScriptRan() == 0) && showCaption)
    {
        if (runtime != nullptr && !runtime->HasLandingScript())
            g_GameflowArrivalDelayMs = 0;
        // The delay is loaded unsigned and multiplied by the float 0.001f.
        float const delaySeconds = static_cast<float>(
            static_cast<double>(g_GameflowArrivalDelayMs) * static_cast<double>(0.001f));
        NNArrivalTextShowBase(delaySeconds);
    }
    RefreshLoadingProgress();
    SetClientFpsCap(RtcSlider::GetFpsCap());
    return true;
}

// Retail: 0x00558a30
void RequestGameflowMissionBriefing()
{
    SetFadeImmediate(1.0f);
    g_GameflowMissionBriefing = true;
}

// Retail: 0x00558a50
void LeaveGameflowBase()
{
    SetClientFpsCap(RtcSlider::GetDefaultFpsCap());
    LeaveClientLocationBase();
    g_GFScriptManager.Shutdown();
    ReleaseSharedCharacterLOD();
    CharacterInfoDB::ResetScripts();
    StopAllClientSounds();
    UnloadClientSoundArchesByCategory(2);
    ReleaseFlashlightTextures();
    ResetEngineInstanceCache();
    SetPlayerBaseID(0);
    SetPlayerLocationID(0);
}

void SetGameflowArrivalDelayMs(unsigned delayMs)
{
    g_GameflowArrivalDelayMs = delayMs;
}

// Retail: 0x00558bf0
void HoldGameflowTime()
{
    g_GameflowHoldUntilFrame = GetClientFrameCount() + 2;
}

// Retail: 0x00558c00
void RequestGameflowStateFive()
{
    g_GameflowStateFive = true;
}

// Retail: 0x0043d590
void SetGameflowLocationBase(unsigned baseID)
{
    g_GameflowLocationBase = baseID;
}

unsigned GetGameflowLocationBase()
{
    return g_GameflowLocationBase;
}

unsigned char g_MissionBriefingNavMapUp = 0;
unsigned char g_MissionBriefingContinue = 0;

// Retail: 0x0043d570
unsigned char IsMissionBriefingNavMapUp()
{
    return g_MissionBriefingNavMapUp;
}

// Retail: 0x0043d580
void RequestMissionBriefingContinue()
{
    g_MissionBriefingContinue = 1;
}

// Retail: 0x00558d60
void ResetGameflowRoomLetterbox()
{
    ICamera* const camera = GetClientRoomCamera();
    if (camera == nullptr)
        return;
    ForgetLetterboxCamera();
    CRoomCamera::UpdateLetterbox(static_cast<CRoomCamera*>(camera), 0.0f);
}

// Retail: 0x00558db0
void ResetHotspotTracking()
{
    g_HotspotTracking = false;
    g_HoveredHotspot = nullptr;
    g_HotspotInputLock = 0;
}

// Retail: 0x00558dd0
void ClearHoveredHotspot()
{
    g_HoveredHotspot = nullptr;
}

// Retail: 0x00558de0
void ClearHoveredHotspotIf(CHotspot* hotspot)
{
    if (hotspot == g_HoveredHotspot)
        g_HoveredHotspot = nullptr;
}

// Retail: 0x00558e90
void ReleaseHoveredHotspot()
{
    g_HotspotTracking = false;
    if (g_HoveredHotspot != nullptr)
    {
        int const zero[2] = {0, 0};
        g_HoveredHotspot->Hovered = 0;
        g_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, zero);
    }
    g_HoveredHotspot = nullptr;
}

// Retail: 0x00559290
void LockHotspotInput()
{
    g_HotspotInputLock = 1;
}

// Retail: 0x005592a0
void UnlockHotspotInput()
{
    g_HotspotInputLock = 0;
}
