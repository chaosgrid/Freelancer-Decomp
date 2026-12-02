// The GF state of the client main loop (being docked at a base) and the Support-file functions
// it drives: entering and leaving a base, the base frame and its tick, mouse tracking over room
// hotspots. The class is declared in gameflow.h.
//
// Retail: freelancer.exe, Client\gf\Gameflow.cpp and Client\supt\PlayerStateLoad.cpp.

#include "GameFlow/gameflow.h"

#include "GameFlow/character_info.h"         // LoadCharacterInfo / PreloadCharacterScripts / ...
#include "NeuroNet/Chat/chat_init.h"              // ChatShowMsgWin (FUN_0046a4a0)
#include "Core/player_state.h" // GetPlayerBaseIDRetail / SetPlayerBaseIDRetail / ...
#include "Common/client_cliobj.h"          // Archetype::ReleaseMaterialEntrySlot (FUN_0041b030)
#include "Core/client_frame_tick.h"      // FUN_00424f30 / FUN_00425080 / FUN_00425140, FUN_0041b2e0
#include "Core/client_state.h"
#include "Interface/event_handler.h"
#include "Common/Graphics/fade_to_black.h"
#include "Space/Effects/flash_light.h"            // LoadFlashlightTextures / ReleaseFlashlightTextures
#include "GameFlow/gf_character_object.h"    // ReleaseSharedCharacterLOD (FUN_00443e90)
#include "GameFlow/gf_hotspot.h"
#include "GameFlow/Thorn/gf_script.h"       // g_GFScriptManager (DAT_0066d2d0)
#include "Core/globals.h"
#include "Interface/event_handler.h"   // HUDCommandRecord (FUN_00576240)
#include "Common/mouse.h"
#include "Interface/loading_screen.h"         // FUN_00579190 / FUN_00579290
#include "Core/main_command_handler.h"   // ClientQuitRequested (FUN_005b2c60)
#include "Common/Audio/sound_arch.h"        // TickClientSoundMixer (FUN_00428040)
#include "GameFlow/location_controller.h"     // the LocationController (DAT_00668708)
#include "NeuroNet/nn_arrival_text.h"        // NNArrivalTextShowBase (FUN_0045b2d0)
#include "NeuroNet/nn_modal.h"               // NNSystemInit / NNSystemShutdown (FUN_0045a100 / FUN_0045a140)
#include "GameFlow/room_camera.h"             // CRoomCamera (FUN_0041a140's receiver)
#include "GameFlow/room_control.h"
#include "Common/Audio/sound_config.h"           // SetClientAudioMode (FUN_00428030)
#include "Space/space_letterbox.h"
#include "Interface/win3d.h"                  // Win3DDrawAll (FUN_0059e300)
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_render.h"

#include "Common/NewCharDB.h"         // RtcSlider
#include "Common/CmnMisc.h"            // SinglePlayer
#include "DACOM/DACOM.h"                  // FDUMP
#include "DALib/DALib.h"                  // DALib::g_Engine (IEngine::ReleaseHandle)

#include <math.h>
#include <stddef.h>
#include <windows.h>

// Retail runs this file's static initializers before Win3D.cpp's, and the mouse depends on it:
// LAB_00559030 (the hotspot handler below, DAT_006799ec) precedes LAB_0059d060 (the Win3D input
// handler DAT_0067dbf0) in the _initterm table, and FUN_00576410 calls the handlers of one id in
// reverse registration order, so Win3D sees every mouse event first and a click on a window
// never reaches a room hotspot. Port: MSVC orders the user segment by link order, which would
// put win3d.obj first and let a character's hotspot take clicks through the NeuroNet windows;
// init_seg(lib) runs this file ahead of every user initializer. Nothing constructed here reads
// another file's dynamic initializer: the HUD registry is a pointer allocated on first insert
// (EnsureHudCmdRegistry), GF only stamps its vptr, the instance cache fills constants.
#pragma warning(push)
#pragma warning(disable : 4073) // initializers put in library initialization area
#pragma init_seg(lib)
#pragma warning(pop)

namespace
{
    char const g_GameflowCpp[] = "E:\\FL\\Scratch\\Source\\Client\\gf\\Gameflow.cpp";
    char const g_SupportCpp[] = "E:\\FL\\Scratch\\Source\\Client\\supt\\PlayerStateLoad.cpp";

    // ------------------------------------------------------------------------------------
    // supt\PlayerStateLoad.cpp globals.
    // ------------------------------------------------------------------------------------
    bool g_GameflowMissionBriefing = false;   // DAT_006799dc -- the base frame answers 8
    bool g_GameflowStateFive = false;         // DAT_006799dd -- the base frame answers 5, once
    bool g_GameflowQuit = false;              // DAT_006799de -- answers 1; only ever zeroed
    float g_GameflowMsRemainder = 0.0f;        // DAT_006799e0 -- the tick's sub-millisecond rest
    // DAT_006799e4 -- the arrival caption's delay in milliseconds. Zeroed by FUN_005588a0 before
    // it is read there; its only other writer is GFScriptSequence::AddScript
    // (SetGameflowArrivalDelayMs).
    unsigned g_GameflowArrivalDelayMs = 0;
    unsigned g_GameflowHoldUntilFrame = 0;     // DAT_006799e8 -- FUN_00558bf0

    // DAT_006799fc / DAT_00679a00 -- the last cursor point the tracking saw (LAB_00558da0, a
    // static initializer, zeroes both).
    int g_HotspotLastCursor[2] = {0, 0};
    bool g_HotspotTracking = false;           // DAT_00679a04
    CHotspot* g_HoveredHotspot = nullptr;      // DAT_00679a08
    int g_HotspotInputLock = 0;                // DAT_00679a0c -- FUN_00559290 / FUN_005592a0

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
            g_HoveredHotspot->m_Hovered = 0;
            g_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, point);
        }
        g_HoveredHotspot = hit;
        if (hit != nullptr)
        {
            hit->m_Hovered = 1;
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

    // FUN_00558e00 (cdecl) -- the tracking for a mouse move. Locked -> false. Otherwise record
    // Point, move the hover, and answer whether something is hovered.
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
        CGameflowHotspotHandler()
        {
            // FUN_00559050.
            static unsigned const IDS[2] = {USER_MOVE, USER_BUTTON0};
            for (unsigned index = 0; index < 2; ++index)
                RegisterEvent(IDS[index]);
        }

        // LAB_005590c0.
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
                g_HoveredHotspot->m_Hovered = 0;
                g_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, zero);
            }
            g_HoveredHotspot = nullptr;
            return hovering;
        }

        // USER_BUTTON0.
        bool OnButton(int const* point)
        {
            // Only a button-down record (+0x18), and not while locked.
            if (HUDCommandRecord()->keyDown == 0)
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
                    g_HoveredHotspot->m_Hovered = 0;
                    g_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, point);
                }
                g_HoveredHotspot = hit;
                if (hit == nullptr)
                    return false;
                hit->m_Hovered = 1;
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
        g_GFScriptManager.Update((int)milliseconds); // FUN_00456650

        float const dt = (float)deltaSeconds;
        TickClientLocationController(dt); // FUN_00439540 on DAT_00668708

        // RoomObject slot 5 for every object whose +0x04 is clear.
        std::list<CRoomObject*>& objects = GetRoomObjectList();
        for (std::list<CRoomObject*>::iterator it = objects.begin(); it != objects.end(); ++it)
        {
            CRoomObject* const object = *it;
            if (object->m_NoUpdate == 0)
                object->Update(deltaSeconds);
        }

        // FUN_0041a140 -- the letterbox update for the room camera (the twin of FUN_0041a420,
        // which the space camera uses).
        UpdateRoomLetterbox(
            static_cast<CRoomCamera*>(GetClientRoomCamera()), dt);
        UpdateFade(dt);              // FUN_00412360
        RefreshHoveredHotspot();     // FUN_00558f80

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

    // FUN_00558c10 (cdecl) -- the base frame: tick, draw, sound, and the next state code.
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
            TickMaterialAnimationPlayback((float)dt); // FUN_0041b2e0
        }
        else
        {
            ReleaseHoveredHotspot(); // FUN_00558e90
        }

        if (BeginClientRenderFrame())
        {
            Win3DSetViewport(nullptr, g_SupportCpp, 0x222);  // FUN_00422610
            Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 1.0f); // FUN_004214d0
            ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH); // FUN_004215e0(0x4100)
            DrawClientLocation();                           // FUN_0043bbc0 on DAT_00668708
            ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);            // FUN_004215e0(0x100)
            Win3DSetDepthFunc(4);                           // FUN_00422120
            Win3DDrawAll();                                 // FUN_0059e300
            if (!IsClientServerTickPaused())                // FUN_0042d730
                DrawFade(GetClientRoomCamera()); // FUN_00412430
            EndClientRenderScene();                         // FUN_00425080
            PresentClientRenderFrame();                     // FUN_00425140
        }

        LoadingScreenReset(); // FUN_00579190

        SetClientAudioMode(CLIENT_AUDIO_MODE_RTC); // FUN_00428030
        TickClientSoundMixer(GetClientRoomCamera(), (float)dt); // FUN_00428040

        int result = 0;
        if (g_GameflowMissionBriefing)
            result = CLIENT_STATE_MISSION_BRIEFING;
        else
            result = g_GameflowQuit ? CLIENT_STATE_QUIT : CLIENT_STATE_STAY;
        if (g_GameflowStateFive)
        {
            g_GameflowStateFive = false;
            result = 5;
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

        // Its static initializer LAB_00437140 only stamps the vptr; the three bytes start at 0
        // (.bss).
        unsigned char m_FirstFramePending = 0; // +0x04
        unsigned char m_BaseEntered = 0;       // +0x05
        unsigned char m_FromIntro = 0;         // +0x06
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
        if (Win3DFindByName("CTID") != nullptr) // FUN_0059da10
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
        // LAB_00437270: FUN_00558850(DAT_0067eca0).
        InitGameflowData();
        m_FirstFramePending = 0;
        m_BaseEntered = 0;
    }

    void CGF::Shutdown()
    {
        // LAB_00437290: FUN_00558870.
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

    void CGF::Destroy()
    {
        // FUN_004372c0.
        LeaveGameflowBase();  // FUN_00558a50
        NNSystemShutdown();   // FUN_0045a140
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

            unsigned const base = GetPlayerBaseIDRetail();        // *FUN_004c4900()
            unsigned location = GetPlayerLocationIDRetail();  // FUN_004c4a00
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
        LoadingScreenReset(); // FUN_00579190
        return 0;
    }

    // DAT_006686a0. Its static initializer LAB_00437140 only stamps the vptr 0x005cae24.
    CGF g_Gameflow;
    static_assert(sizeof(void*) != 4 || offsetof(CGF, m_FirstFramePending) == 0x04, "CGF +0x04");
    static_assert(sizeof(void*) != 4 || offsetof(CGF, m_FromIntro) == 0x06, "CGF +0x06");

    // DAT_00667e50 (0x804 bytes). See ResetEngineInstanceCache in gameflow.h.
    struct EngineInstanceCache
    {
        // LAB_00434920 (static init), with atexit LAB_00434950 -- the destructor below.
        EngineInstanceCache()
        {
            for (int index = 0; index < 0x100; ++index)
            {
                m_Handles[index] = INVALID_ARCHETYPE_INDEX;
                m_Entries[index] = nullptr;
            }
            m_Count = 0;
        }

        // LAB_00434950: FUN_004348b0's body on this table.
        ~EngineInstanceCache()
        {
            Reset();
        }

        // FUN_004348b0. Count is re-read after every release; the handle goes to IEngine slot
        // 15 without a -1 test.
        void Reset()
        {
            for (int index = 0; index < m_Count; ++index)
            {
                Archetype::ReleaseMaterialEntrySlot(&m_Entries[index]); // FUN_0041b030
                DALib::g_Engine->ReleaseHandle(m_Handles[index]);         // vt+0x3c
            }
            for (int index = 0; index < 0x100; ++index)
            {
                m_Handles[index] = INVALID_ARCHETYPE_INDEX;
                m_Entries[index] = nullptr;
            }
            m_Count = 0;
        }

        ArchetypeIndex m_Handles[0x100];                // +0x000
        Archetype::CliMaterialEntry* m_Entries[0x100]; // +0x400 (DAT_00668250)
        int m_Count;                                    // +0x800 (DAT_00668650)
    };

    EngineInstanceCache g_EngineInstanceCache; // DAT_00667e50
}

void ResetEngineInstanceCache()
{
    // FUN_004348b0 (thiscall, ECX = 0x00667e50 at every call site).
    g_EngineInstanceCache.Reset();
}

IEnvironment* GetGameflowState()
{
    // FUN_00437420.
    return &g_Gameflow;
}

void InitGameflowData()
{
    // FUN_00558850. Retail first calls an ICF-folded empty body (IDPMsgHandler::OnDisconnect).
    BuildClientLocationMaps();   // FUN_004393b0 on DAT_00668708
    LoadCharacterInfo();         // FUN_004354e0
    PreloadCharacterScripts();   // FUN_004355e0
}

bool ShutdownGameflow()
{
    // FUN_00558870.
    ShutdownCharacterInfo();     // FUN_00435500
    ClearClientLocationMaps();   // FUN_00439260 on DAT_00668708
    ClearRoomObjectList();       // FUN_00559380
    ResetEngineInstanceCache();  // FUN_004348b0 on DAT_00667e50
    return ReportLeakedHotspots(); // FUN_00556200
}

bool EnterGameflowBase(unsigned baseID, unsigned locationID, bool fromIntro)
{
    // FUN_005588a0.
    LoadingScreenStart();                     // FUN_00579290
    ResetClientLocationController();         // FUN_00439200 on DAT_00668708
    SetClientLocationInTransition();          // DAT_00668761 (controller +0x59) = 1
    g_GameflowArrivalDelayMs = 0;             // DAT_006799e4
    SetPlayerBaseIDRetail(baseID);            // FUN_004c4910(&BaseId)
    SetPlayerLocationIDRetail(locationID); // FUN_004c4a10(LocationId)
    SetGameflowLocationBase(baseID);          // FUN_0043d590
    LoadFlashlightTextures();                 // FUN_00557550
    PreloadClientSoundArchesByCategory(2);    // FUN_0042acb0
    RefreshLoadingProgress();
    SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);                    // FUN_00428030(3)
    RefreshLoadingProgress();
    SetFadeImmediate(1.0f);                   // FUN_00412070(1.0f)
    // FUN_00412050(0, (float)(1.0 / DAT_0061650c)).
    SetFadeTarget(0.0f, static_cast<float>(1.0 / static_cast<double>(GetFadeDuration())));
    RefreshLoadingProgress();
    ResetHotspotTracking();                   // FUN_00558db0
    MouseSetCursor("arrow", false);           // FUN_0041dde0("arrow", 0)
    RefreshLoadingProgress();
    g_GFScriptManager.RegisterEvents();       // FUN_004564d0 on DAT_0066d2d0
    g_GameflowMsRemainder = 0.0f;             // DAT_006799e0
    RefreshLoadingProgress();
    g_GameflowMissionBriefing = false;       // DAT_006799dc
    g_GameflowStateFive = false;             // DAT_006799dd
    g_GameflowQuit = false;                  // DAT_006799de
    RoomControlSetLandingPending(fromIntro ? 0 : 1); // FUN_004489f0
    // DAT_00668760 = 1 -- the LocationController's +0x58, which the next FUN_0043bab0 reads and
    // clears.
    SetClientLocationKeepAudio();
    RefreshLoadingProgress();

    if (locationID == 0)
    {
        EnterClientLocationBase(baseID);      // FUN_0043b290
    }
    else
    {
        SetClientLocationBase(baseID);        // FUN_0043b570
        // FUN_0043bab0 (room audio) then FUN_0043b6b0 (the location).
        ApplyClientLocationAudio(locationID);
        ChangeClientLocation(locationID);
    }
    RefreshLoadingProgress();

    // The arrival caption, unless the room runtime's +0x517 is set or the base was entered from
    // the intro. A runtime whose FUN_0044ab60 is false zeroes the delay first.
    CRoomRuntime* const runtime = GetClientCurrentLocationRuntime();
    bool const showCaption = !fromIntro;
    if ((runtime == nullptr || RoomControlStartScriptRan(runtime) == 0) && showCaption)
    {
        if (runtime != nullptr && !runtime->HasLandingScript())
            g_GameflowArrivalDelayMs = 0;
        // The delay is loaded unsigned and multiplied by the float 0.001f.
        float const delaySeconds = static_cast<float>(
            static_cast<double>(g_GameflowArrivalDelayMs) * static_cast<double>(0.001f));
        NNArrivalTextShowBase(delaySeconds);  // FUN_0045b2d0
    }
    RefreshLoadingProgress();
    SetClientFpsCap(RtcSlider::GetFpsCap()); // DAT_00610a0c
    return true;
}

void RequestGameflowMissionBriefing()
{
    // FUN_00558a30.
    SetFadeImmediate(1.0f);
    g_GameflowMissionBriefing = true;
}

void LeaveGameflowBase()
{
    // FUN_00558a50.
    SetClientFpsCap(RtcSlider::GetDefaultFpsCap()); // DAT_00610a0c
    LeaveClientLocationBase();                // FUN_0043b3e0 on DAT_00668708
    g_GFScriptManager.Shutdown();             // FUN_004564e0 on DAT_0066d2d0
    ReleaseSharedCharacterLOD();              // FUN_00443e90 (DAT_00668948)
    ResetCharacterScripts();                  // FUN_00435630
    StopAllClientSounds();                    // FUN_004284f0
    UnloadClientSoundArchesByCategory(2);     // FUN_0042ad30
    ReleaseFlashlightTextures();              // FUN_005575e0
    ResetEngineInstanceCache();               // FUN_004348b0 on DAT_00667e50
    SetPlayerBaseIDRetail(0);                 // FUN_004c4910(&0)
    SetPlayerLocationIDRetail(0);         // FUN_004c4a10(0)
}

void SetGameflowArrivalDelayMs(unsigned delayMs)
{
    g_GameflowArrivalDelayMs = delayMs;
}

void HoldGameflowTime()
{
    // FUN_00558bf0.
    g_GameflowHoldUntilFrame = GetClientFrameCount() + 2;
}

void RequestGameflowStateFive()
{
    // FUN_00558c00.
    g_GameflowStateFive = true;
}

void SetGameflowLocationBase(unsigned baseID)
{
    // FUN_0043d590.
    g_GameflowLocationBase = baseID;
}

unsigned GetGameflowLocationBase()
{
    // DAT_00668784 as LAB_0043d360 reads it (MissionBriefing state +0x10).
    return g_GameflowLocationBase;
}

unsigned char g_MissionBriefingNavMapUp = 0;
unsigned char g_MissionBriefingContinue = 0;

unsigned char IsMissionBriefingNavMapUp()
{
    // FUN_0043d570.
    return g_MissionBriefingNavMapUp;
}

void RequestMissionBriefingContinue()
{
    // FUN_0043d580.
    g_MissionBriefingContinue = 1;
}

void ResetGameflowRoomLetterbox()
{
    // FUN_00558d60.
    ICamera* const camera = GetClientRoomCamera();
    if (camera == nullptr)
        return;
    ForgetLetterboxCamera(); // FUN_0041a3d0
    // FUN_0041a140(Camera, 0.0f).
    UpdateRoomLetterbox(static_cast<CRoomCamera*>(camera), 0.0f);
}

void ResetHotspotTracking()
{
    // FUN_00558db0.
    g_HotspotTracking = false;
    g_HoveredHotspot = nullptr;
    g_HotspotInputLock = 0;
}

void ClearHoveredHotspot()
{
    // FUN_00558dd0.
    g_HoveredHotspot = nullptr;
}

void ClearHoveredHotspotIf(CHotspot* hotspot)
{
    // FUN_00558de0.
    if (hotspot == g_HoveredHotspot)
        g_HoveredHotspot = nullptr;
}

void ReleaseHoveredHotspot()
{
    // FUN_00558e90.
    g_HotspotTracking = false;
    if (g_HoveredHotspot != nullptr)
    {
        int const zero[2] = {0, 0};
        g_HoveredHotspot->m_Hovered = 0;
        g_HoveredHotspot->SendEvent(HOTSPOT_EVENT_LEAVE, zero);
    }
    g_HoveredHotspot = nullptr;
}

void LockHotspotInput()
{
    // FUN_00559290.
    g_HotspotInputLock = 1;
}

void UnlockHotspotInput()
{
    // FUN_005592a0.
    g_HotspotInputLock = 0;
}
