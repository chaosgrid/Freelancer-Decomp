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
#include "LocationController.h"     // the LocationController (DAT_00668708)
#include "NeuroNet/NNArrivalText.h"
#include "NeuroNet/NNModal.h"
#include "RoomCamera.h"             // CRoomCamera (FUN_0041a140's receiver)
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
#include "EngBase/EngBase.h"              // IEngine::ReleaseHandle

#include <math.h>
#include <stddef.h>
#include <windows.h>

// Retail runs this file's static initializers before Win3D.cpp's, and the mouse depends on it:
// LAB_00559030 (the hotspot handler below, DAT_006799ec) precedes LAB_0059d060 (the Win3D input
// handler DAT_0067dbf0) in the _initterm table, and FUN_00576410 calls the handlers of one id in
// reverse registration order, so Win3D sees every mouse event first and a click on a window
// never reaches a room hotspot. Port: MSVC orders the user segment by link order, which would
// put win3d.Obj first and let a character's hotspot take clicks through the NeuroNet windows;
// init_seg(lib) runs this file ahead of every user initializer. Nothing constructed here reads
// another file's dynamic initializer: the HUD registry is a pointer allocated on first insert
// (EnsureHudCmdRegistry), GF only stamps its vptr, the instance cache fills constants.
#pragma warning(push)
#pragma warning(disable : 4073) // initializers put in library initialization area
#pragma init_seg(lib)
#pragma warning(pop)

// Types and helpers local to this file.
namespace
{
    char const g_GameflowCpp[] = "E:\\FL\\Scratch\\Source\\Client\\gf\\Gameflow.cpp";
    char const g_SupportCpp[] = "E:\\FL\\Scratch\\Source\\Client\\supt\\Support.cpp";

    // ------------------------------------------------------------------------------------
    // supt\Support.cpp globals.
    // ------------------------------------------------------------------------------------
    bool g_GameflowMissionBriefing = false;   // DAT_006799dc -- the base frame answers 8
    bool g_GameflowStateFive = false;         // DAT_006799dd -- the base frame answers 5, once
    bool g_GameflowQuit = false;              // DAT_006799de -- answers 1; only ever zeroed
    float g_GameflowMsRemainder = 0.0f;        // DAT_006799e0 -- the tick's sub-millisecond rest
    // DAT_006799e4 -- the arrival caption's delay in milliseconds. Zeroed by FUN_005588a0 before
    // it is read there; its only other writer is GFScriptSequence::AddScript
    // (SetGameflowArrivalDelayMs).
    unsigned g_GameflowArrivalDelayMs = 0;
    unsigned g_GameflowHoldUntilFrame = 0;

    // DAT_006799fc / DAT_00679a00 -- the last cursor point the tracking saw (LAB_00558da0, a
    // static initializer, zeroes both).
    int g_HotspotLastCursor[2] = {0, 0};
    bool g_HotspotTracking = false;
    CHotspot* g_HoveredHotspot = nullptr;
    int g_HotspotInputLock = 0;

    // DAT_00668784 -- FUN_0043d590's store; the MissionBriefing state's +0x10, which its update
    // LAB_0043d360 hands to FUN_004c4910 by address.
    unsigned g_GameflowLocationBase = 0;

    // FUN_00558e00's and FUN_00558ed0's shared first half, and FUN_00558f80's body: find the
    // hotspot under Point and move the hover to it -- the old one gets m_Hovered = 0 and a leave
    // (2), the new one m_Hovered = 1 and an enter (1), both with Point.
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

    // FUN_00558d80 (thiscall on an 8-byte point, RET 4): a packed mouse lParam into
    // {low word, high word}, both zero-extended.
    void UnpackCursorPoint(int* out, unsigned long packed)
    {
        out[0] = (int)(packed & 0xffff);
        out[1] = (int)(packed >> 16);
    }

    // The tracking for a mouse move. Locked -> false. Otherwise record
    // Point, move the hover, and answer whether something is hovered.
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

    // FUN_00558ed0 (cdecl) -- the tracking for a mouse button message. As FUN_00558e00, then
    // the hovered hotspot (if any) gets event 3 for WM_LBUTTONDOWN (0x201) and -1 (which
    // FUN_00555f00 ignores) for anything else; true when there was a hovered hotspot.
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

    // FUN_00558f80 (cdecl) -- once a frame from FUN_00558ac0: while tracking and not locked,
    // re-test the last cursor point (the room may have moved under a still mouse).
    void RefreshHoveredHotspot()
    {
        if (!g_HotspotTracking)
            return;
        if (g_HotspotInputLock != 0)
            return;
        g_HotspotTracking = true;
        MoveHotspotHover(g_HotspotLastCursor);
    }

    // DAT_006799ec -- the Support file's Event::Handler (vftable 0x005e1494, one slot
    // LAB_005590c0). Static initializer LAB_00559030: FUN_00559050 registers USER_MOVE (5) and
    // USER_BUTTON0 (6) through FUN_005760d0; atexit LAB_00559280 -> thunk_FUN_00576010.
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
            // Only a button-down record (+0x18), and not while locked.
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

    // FUN_00558ac0 (cdecl, double) -- the base's world tick.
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
        TickClientLocationController(dt); // FUN_00439540 on DAT_00668708

        // RoomObject slot 5 for every object whose +0x04 is clear.
        std::list<CRoomObject*>& objects = GetRoomObjectList();
        for (std::list<CRoomObject*>::iterator it = objects.begin(); it != objects.end(); ++it)
        {
            CRoomObject* const object = *it;
            if (object->NoUpdate == 0)
                object->Update(deltaSeconds);
        }

        // FUN_0041a140 -- the letterbox update for the room camera (the twin of FUN_0041a420,
        // which the space camera uses).
        CRoomCamera::UpdateLetterbox(
            static_cast<CRoomCamera*>(GetClientRoomCamera()), dt);
        UpdateFade(dt);
        RefreshHoveredHotspot();

        // With the letterbox and the fade all exactly 0.0 (x87 equality: a NaN does not pass), a
        // current room runtime whose +0x1338 is clear, and the software cursor not drawn: draw
        // it again.
        if (!(GetLetterboxTarget() == 0.0f))
            return;
        if (!(GetLetterboxAmount() == 0.0f))
            return;
        if (!(GetFadeTarget() == 0.0f))
            return;
        if (!(GetFadeLevel() == 0.0f))
            return;
        // FUN_00438c00: FUN_0043a460's lookup through the controller's static +0x38.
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
        // Zeroed while the frame counter has not passed DAT_006799e8 (unsigned).
        double dt = GetClientFrameTimeCapped();
        if (!(GetClientFrameCount() > g_GameflowHoldUntilFrame))
            dt = 0.0;

        // FUN_0042d740 holds the world -> only the hover is dropped.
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
            DrawClientLocation();                           // FUN_0043bbc0 on DAT_00668708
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

        int result = CLIENT_STATE_STAY;
        if (g_GameflowMissionBriefing)
            result = CLIENT_STATE_MISSION_BRIEFING;
        else
            result = g_GameflowQuit ? CLIENT_STATE_QUIT : CLIENT_STATE_STAY;
        if (g_GameflowStateFive)
        {
            g_GameflowStateFive = false;
            result = CLIENT_STATE_LAUNCHING;
        }
        return result;
    }

    // --------------------------------------------------------------------------------------
    // The GF state object (DAT_006686a0), RTTI .?AUGF@@ (COL 0x005e8734), vftable 0x005cae24,
    // fifteen slots:
    //   0 LAB_00437150  1 LAB_004371e0  2 LAB_00437200  3 LAB_00437230  4 LAB_0043d160
    //   5 LAB_00437260  6 0x0053e4a0    7 LAB_0051ca40  8 LAB_00437270  9 LAB_00437290
    //   10 0x00401e90   11 LAB_00437400 12 LAB_004372a0 13 FUN_004372c0 14 LAB_004372e0
    // --------------------------------------------------------------------------------------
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
        // Its static initializer LAB_00437140 only stamps the vptr; the three bytes start at 0
        // (.bss).
        unsigned char m_FirstFramePending = 0;
        unsigned char m_BaseEntered = 0;
        unsigned char m_FromIntro = 0;
    };

    // Slot 0 (LAB_00437150) -- a key message. With the "CTID" window up (FUN_0046a480) it is
    // consumed at once. Every arm of retail's switch on Message (some ask FUN_0044fd00, always
    // false) ends in the two GetKeyState calls, their results dropped, and true.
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

    // Slot 1 (LAB_004371e0) -- FUN_0044fd00: false.
    bool CGF::Slot01(unsigned a, unsigned b, unsigned c)
    {
        (void)a;
        (void)b;
        (void)c;
        return false;
    }

    // Slot 2 (LAB_00437200) -- a mouse move: true whatever FUN_00558e00 said.
    bool CGF::OnMouseMove(unsigned a, unsigned b, unsigned long packed)
    {
        (void)a;
        (void)b;
        int point[2] = {0, 0};
        UnpackCursorPoint(point, packed);
        TrackHotspotMouseMove(point);
        return true;
    }

    // Slot 3 (LAB_00437230) -- a mouse button: FUN_00558ed0 is the answer.
    bool CGF::OnMouseButton(unsigned a, unsigned message, unsigned b, unsigned long packed)
    {
        (void)a;
        (void)b;
        int point[2] = {0, 0};
        UnpackCursorPoint(point, packed);
        return TrackHotspotMouseButton(message, point);
    }

    // Slot 4 (LAB_0043d160, shared with MissionBriefing).
    bool CGF::Slot04(unsigned a, unsigned b, unsigned c)
    {
        (void)a;
        (void)b;
        (void)c;
        return true;
    }

    // Slot 5 (LAB_00437260) -- FUN_00558e90.
    void CGF::Slot05()
    {
        ReleaseHoveredHotspot();
    }

    // Slot 6 (0x0053e4a0) -- empty (the ICF-folded body IDPMsgHandler::OnAddHost shares).
    void CGF::Slot06(unsigned a)
    {
        (void)a;
    }

    // Slot 7 (LAB_0051ca40) -- the environment type FUN_005b0880 and the sound frame read
    // (IntroFocus answers 2).
    int CGF::GetEnvironmentType()
    {
        return ENVIRONMENT_GAMEFLOW;
    }

    void CGF::PreInit()
    {
        InitGameflowData();
        m_FirstFramePending = 0;
        m_BaseEntered = 0;
    }

    void CGF::Shutdown()
    {
        ShutdownGameflow();
    }

    // Slot 10 (0x00401e90) -- empty. Code 4 of the state machine calls it.
    void CGF::Slot10()
    {
    }

    // Slot 11 (LAB_00437400) -- FUN_00558d60(Width, Height), which reads neither.
    void CGF::Resize(int width, int height)
    {
        (void)width;
        (void)height;
        ResetGameflowRoomLetterbox();
    }

    bool CGF::Init(int param)
    {
        // LAB_004372a0. Only the argument's low byte is read (FUN_005b2a30 case 3 pushes a
        // dword whose low byte it set).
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

    int CGF::Update(float deltaSeconds)
    {
        // LAB_004372e0. The argument is not read.
        (void)deltaSeconds;
        CGF* const state = this;
        if (state->m_FirstFramePending == 1)
        {
            // The first frame enters the base.
            state->m_FirstFramePending = 0;
            RefreshLoadingProgress();
            // FUN_0045a100 -- the NN system (NN_MainButton and the voice init).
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
            if ((base & 0x3fffffff) != 0)
                EnterGameflowBase(base, location, state->m_FromIntro != 0);
            RefreshLoadingProgress();
            state->m_BaseEntered = 1;
            if (!SinglePlayer() && !ClientQuitRequested())
            {
                // FUN_0046a4a0 -- DAT_0066da88 = 1 and the chat window DAT_0066da80's
                // +0x6c |= 3.
                ChatShowMsgWin(true);
            }
            RefreshLoadingProgress();
        }

        if (!ClientQuitRequested() && state->m_BaseEntered == 1)
            return UpdateGameflowBaseFrame();

        // A black frame -- FUN_00564f90 outside the scene, then the scene with the Win3D roots
        // unless the client is quitting.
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

    // DAT_006686a0. Its static initializer LAB_00437140 only stamps the vptr 0x005cae24.
    CGF g_Gameflow;

    // DAT_00667e50 (0x804 bytes). See ResetEngineInstanceCache in GF.h.
    struct EngineInstanceCache
    {
        // LAB_00434920 (static init), with atexit LAB_00434950 -- the destructor below.
        EngineInstanceCache()
        {
            for (int index = 0; index < 0x100; ++index)
            {
                Handles[index] = INVALID_ARCHETYPE_INDEX;
                Entries[index] = nullptr;
            }
            Count = 0;
        }

        // LAB_00434950: FUN_004348b0's body on this table.
        ~EngineInstanceCache()
        {
            Reset();
        }

        // Count is re-read after every release; the handle goes to IEngine slot
        // 15 without a -1 test.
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
    // FUN_004348b0 (thiscall, ECX = 0x00667e50 at every call site).
    g_EngineInstanceCache.Reset();
}

// Retail: 0x00437420
IEnvironment* GetGameflowState()
{
    return &g_Gameflow;
}

void InitGameflowData()
{
    // FUN_00558850. Retail first calls an ICF-folded empty body (IDPMsgHandler::OnDisconnect).
    BuildClientLocationMaps();   // FUN_004393b0 on DAT_00668708
    LoadCharacterInfo();
    PreloadCharacterScripts();
}

// Retail: 0x00558870
bool ShutdownGameflow()
{
    CharacterInfoDB::Shutdown();
    ClearClientLocationMaps();   // FUN_00439260 on DAT_00668708
    ClearRoomObjectList();
    ResetEngineInstanceCache();  // FUN_004348b0 on DAT_00667e50
    return ReportLeakedHotspots();
}

// Retail: 0x005588a0
bool EnterGameflowBase(unsigned baseID, unsigned locationID, bool fromIntro)
{
    LoadingScreenStart();
    ResetClientLocationController();         // FUN_00439200 on DAT_00668708
    SetClientLocationInTransition();          // DAT_00668761 (controller +0x59) = 1
    g_GameflowArrivalDelayMs = 0;
    SetPlayerBaseID(baseID);            // FUN_004c4910(&BaseId)
    SetPlayerLocationID(locationID); // FUN_004c4a10(LocationId)
    SetGameflowLocationBase(baseID);
    LoadFlashlightTextures();
    PreloadClientSoundArchesByCategory(2);
    RefreshLoadingProgress();
    SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);
    RefreshLoadingProgress();
    SetFadeImmediate(1.0f);
    // FUN_00412050(0, (float)(1.0 / DAT_0061650c)).
    SetFadeTarget(0.0f, static_cast<float>(1.0 / static_cast<double>(GetFadeDuration())));
    RefreshLoadingProgress();
    ResetHotspotTracking();
    MouseSetCursor("arrow", false);           // FUN_0041dde0("arrow", 0)
    RefreshLoadingProgress();
    g_GFScriptManager.RegisterEvents();       // FUN_004564d0 on DAT_0066d2d0
    g_GameflowMsRemainder = 0.0f;
    RefreshLoadingProgress();
    g_GameflowMissionBriefing = false;
    g_GameflowStateFive = false;
    g_GameflowQuit = false;
    RoomControlSetLandingPending(fromIntro ? 0 : 1);
    // DAT_00668760 = 1 -- the LocationController's +0x58, which the next FUN_0043bab0 reads and
    // clears.
    SetClientLocationKeepAudio();
    RefreshLoadingProgress();

    if (locationID == 0)
    {
        EnterClientLocationBase(baseID);
    }
    else
    {
        SetClientLocationBase(baseID);
        // FUN_0043bab0 (room audio) then FUN_0043b6b0 (the location).
        ApplyClientLocationAudio(locationID);
        ChangeClientLocation(locationID);
    }
    RefreshLoadingProgress();

    // The arrival caption, unless the room runtime's +0x517 is set or the base was entered from
    // the intro. A runtime whose FUN_0044ab60 is false zeroes the delay first.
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
    LeaveClientLocationBase();                // FUN_0043b3e0 on DAT_00668708
    g_GFScriptManager.Shutdown();             // FUN_004564e0 on DAT_0066d2d0
    ReleaseSharedCharacterLOD();
    CharacterInfoDB::ResetScripts();
    StopAllClientSounds();
    UnloadClientSoundArchesByCategory(2);
    ReleaseFlashlightTextures();
    ResetEngineInstanceCache();               // FUN_004348b0 on DAT_00667e50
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
    // DAT_00668784 as LAB_0043d360 reads it (MissionBriefing state +0x10).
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
    // FUN_0041a140(Camera, 0.0f).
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
