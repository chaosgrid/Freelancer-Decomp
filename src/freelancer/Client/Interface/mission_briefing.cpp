// The MissionBriefing client state: shows the briefing window with the NeuroNetNavMap in
// briefing mode and returns to space once the player continues. Declared in
// mission_briefing.h.
//
// Retail: freelancer.exe, class MissionBriefing.

#include "Interface/mission_briefing.h"

#include "NeuroNet/Missions/best_path.h"              // BestPathGetWaypointCount, g_BestPaths
#include "Core/player_state.h" // SetPlayerBaseIDRetail, GetPlayerStarSystemIDRetail
#include "NeuroNet/Chat/chat_init.h"              // ChatIsInputOpen
#include "Core/client_frame_tick.h"
#include "GameFlow/gameflow.h"               // DAT_00668780 / DAT_00668781 / DAT_00668784
#include "Common/mouse.h"          // MouseSetCursor, SetClientMouseCursorDrawFlag
#include "Interface/loading_screen.h"         // LoadingScreenReset
#include "Common/Audio/sound_arch.h"        // TickClientSoundMixer, SetClientBackgroundMusic
#include "Interface/ui_sounds.h"           // IsAnyUISoundPlaying
#include "NeuroNet/nn_modal.h"               // NNSystemInit / NNSystemShutdown
#include "NeuroNet/Controls/nn_static_control.h"      // StaticControl::Init
#include "NeuroNet/Missions/nn_story_star.h"          // StoryStarReset
#include "Interface/win3d.h"                  // Win3DDrawAll, Win3DDeleteTree
#include "Interface/win3d_render.h"           // ClearWin3DBuffersToColor
#include "Interface/win_factory.h"            // WinFactoryCreate

#include "common_universe.h"        // Universe::get_system
#include "dacom.h"                  // FDUMP

#include <windows.h>

namespace
{
    // .rdata 0x005cb0d0.
    char const g_BriefingWindowMesh[] = "Interface\\NeuroNet\\Inventory\\repairblackbox.3db";

    // RTTI .?AUMissionBriefing@@; the slot map is in mission_briefing.h.
    struct CMissionBriefing : public IEnvironment  // retail: MissionBriefing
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

        // Its static initializer LAB_0043d120 only stamps the vptr; the rest is .bss zero until
        // slot 8 runs.
        unsigned char m_FirstFramePending = 0; // +0x04
        CWin3D* m_ParentWindow = nullptr;        // +0x08 "BriefingParentWindow"
        // +0x0c / +0x0d / +0x10: g_MissionBriefingNavMapUp, g_MissionBriefingContinue and
        // DAT_00668784 (gameflow.cpp).
        unsigned char m_Idle = 0;              // +0x14
    };

    // The frame both halves of Update draw (inlined twice in retail).
    void DrawBriefingFrame(float deltaSeconds)
    {
        TickClientSoundMixer(nullptr, deltaSeconds);
        if (!BeginClientRenderFrame())
            return;
        unsigned char const black[4] = {0, 0, 0, 0xff};
        ClearWin3DBuffersToColor(black);
        Win3DDrawAll();
        EndClientRenderScene();
        PresentClientRenderFrame();
    }

    // The exit both Destroy and Update take (inlined in retail).
    void LeaveBriefing(CMissionBriefing* state)
    {
        state->m_Idle = 1;
        state->m_FirstFramePending = 1;
        g_MissionBriefingContinue = 0;
        state->m_ParentWindow->m_Flags = (unsigned char)(
            state->m_ParentWindow->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        SetPlayerBaseIDRetail(0);
        NNSystemShutdown();
    }

    // Slot 0 (LAB_0043d130). Unless the chat input "CTID" is up, GetKeyState(VK_SHIFT) and
    // GetKeyState(VK_CONTROL) with their results dropped; true either way.
    bool CMissionBriefing::OnKeyMessage(unsigned a, unsigned message, unsigned b, unsigned c)
    {
        (void)a;
        (void)message;
        (void)b;
        (void)c;
        if (!ChatIsInputOpen())
        {
            GetKeyState(VK_SHIFT);
            GetKeyState(VK_CONTROL);
        }
        return true;
    }

    // Slots 1, 2 and 4 (LAB_0043d160).
    bool CMissionBriefing::Slot01(unsigned a, unsigned b, unsigned c)
    {
        (void)a;
        (void)b;
        (void)c;
        return true;
    }

    bool CMissionBriefing::OnMouseMove(unsigned a, unsigned b, unsigned long packed)
    {
        (void)a;
        (void)b;
        (void)packed;
        return true;
    }

    bool CMissionBriefing::Slot04(unsigned a, unsigned b, unsigned c)
    {
        (void)a;
        (void)b;
        (void)c;
        return true;
    }

    // Slot 3 (LAB_0043d150).
    bool CMissionBriefing::OnMouseButton(unsigned a, unsigned message, unsigned b, unsigned long packed)
    {
        (void)a;
        (void)message;
        (void)b;
        (void)packed;
        return true;
    }

    // Slots 5 and 10 (0x00401e90).
    void CMissionBriefing::Slot05()
    {
    }

    void CMissionBriefing::Slot10()
    {
    }

    // Slot 6 (0x0053e4a0).
    void CMissionBriefing::Slot06(unsigned a)
    {
        (void)a;
    }

    // Slot 7 (LAB_0043d2e0) -- GF answers 1, IntroFocus 2.
    int CMissionBriefing::GetEnvironmentType()
    {
        return ENVIRONMENT_MISSION_BRIEFING;
    }

    // Slot 8 (LAB_0043d170).
    void CMissionBriefing::PreInit()
    {
        CMissionBriefing* const state = this;
        state->m_FirstFramePending = 1;
        g_MissionBriefingNavMapUp = 0;
        g_MissionBriefingContinue = 0;
        SetGameflowLocationBase(0);
        state->m_Idle = 1;
        state->m_ParentWindow = WinFactoryCreate("BriefingParentWindow", "StaticControl", nullptr,
                                               nullptr);
        if (state->m_ParentWindow == nullptr)
            return;
        // Init flags: only NoWireRender and NoClearRender set.
        Vector const offset = {0.0f, 0.0f, 0.0f};
        Vector const halfExtents = {0.0f, 0.0f, 0.0f};
        Vector const startYpr = {0.0f, 0.0f, 0.0f};
        static_cast<CNNStaticControl*>(state->m_ParentWindow)
            ->Init(g_BriefingWindowMesh, &offset, nullptr, &halfExtents, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0,
                   &startYpr);
        Vector const position = {-0.62f, 0.3f, -1.25f};
        state->m_ParentWindow->SetPosition(&position);
        // Hidden until the first frame.
        state->m_ParentWindow->m_Flags = (unsigned char)(
            state->m_ParentWindow->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }

    // Slot 9 (LAB_0043d260) -- Win3DDeleteTree's body inlined.
    void CMissionBriefing::Shutdown()
    {
        if (m_ParentWindow == nullptr)
            return;
        Win3DDeleteTree(m_ParentWindow);
        m_ParentWindow = nullptr;
    }

    // Slot 11 (0x0053aaa0).
    void CMissionBriefing::Resize(int width, int height)
    {
        (void)width;
        (void)height;
    }

    // Slot 12 (LAB_0043d2f0). The argument is not read.
    bool CMissionBriefing::Init(int param)
    {
        (void)param;
        m_Idle = 0;
        return true;
    }

    // Slot 13 (LAB_0043d300).
    void CMissionBriefing::Destroy()
    {
        CMissionBriefing* const state = this;
        // Only while the briefing is up (first frame done) and the window exists.
        if (state->m_FirstFramePending != 0 || state->m_ParentWindow == nullptr)
            return;
        LeaveBriefing(state);
        StoryStarReset();
        // The window's first child, the NeuroNetNavMap, gets the close message 0xef02.
        CWin3D* const navMap = state->m_ParentWindow->GetChildHead();
        if (navMap != nullptr)
            navMap->ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }

    // Slot 14 (LAB_0043d360, RET 4).
    int CMissionBriefing::Update(float deltaSeconds)
    {
        CMissionBriefing* const state = this;

        // An unordered DeltaSeconds does not count as 0, as retail's x87 test.
        if (deltaSeconds == 0.0f || g_MissionBriefingContinue != 0)
        {
            DrawBriefingFrame(deltaSeconds);
            // With the continue request up, wait while a UI sound plays.
            if (g_MissionBriefingContinue != 0 && IsAnyUISoundPlaying())
                return 0;
        }

        if (state->m_Idle != 0)
            return 0;

        if (state->m_FirstFramePending != 0)
        {
            // No route, an empty route list, or a route whose Text MadLibId is 1 or 2: no
            // briefing, back to space.
            if (BestPathGetWaypointCount() == 0)
            {
                StoryStarReset();
                return 2;
            }
            if (g_BestPaths.empty())
            {
                StoryStarReset();
                return 2;
            }
            unsigned const madLibID = g_BestPaths.begin()->second.text.m_MadLibID;
            if (madLibID == 2 || madLibID == 1)
            {
                StoryStarReset();
                return 2;
            }

            // No NN_MainButton.
            state->m_FirstFramePending = 0;
            NNSystemInit(false);
            state->m_ParentWindow->m_Flags = (unsigned char)(
                state->m_ParentWindow->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
            SetPlayerBaseIDRetail(GetGameflowLocationBase());
            // The nav map's Create reads the "being built" flag. No null test on the create.
            g_MissionBriefingNavMapUp = 1;
            CWin3D* const navMap = WinFactoryCreate("NeuroNetNavMap", "NeuroNetNavMap",
                                                   state->m_ParentWindow, nullptr);
            navMap->ProcessMessage(WIN_MSG_SHOW, 0, 0);
            navMap->m_Flags =
                (unsigned char)(navMap->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
            g_MissionBriefingNavMapUp = 0;
            MouseSetCursor("arrow", false);
            SetClientMouseCursorDrawFlag(1);
            // The player's system's space music; no system, no music change.
            Universe::ISystem const* const system =
                Universe::GetSystem(GetPlayerStarSystemIDRetail());
            if (system != nullptr)
                SetClientBackgroundMusic(system->GetSpaceMusic(), 1, -1.0f);
        }

        DrawBriefingFrame(deltaSeconds);

        if (g_MissionBriefingContinue == 0)
        {
            LoadingScreenReset();
            SetClientMouseCursorDrawFlag(1);
            return 0;
        }

        // The nav map asked to continue.
        LeaveBriefing(state);
        StoryStarReset();
        return 2;
    }

    // DAT_00668774. Its static initializer LAB_0043d120 only stamps the vptr; the rest is .bss
    // zero until slot 8 runs.
    CMissionBriefing g_MissionBriefing;
}

IEnvironment* GetMissionBriefingState()
{
    // FUN_0043d560.
    return &g_MissionBriefing;
}
