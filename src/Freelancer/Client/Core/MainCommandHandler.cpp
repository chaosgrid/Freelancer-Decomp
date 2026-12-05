// The global key-command handler of the client and the flags it keeps: quit, pause, reset,
// full screen and screen shot, plus the screen shot writer.
//
// The handler is described in MainCommandHandler.h.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "MainCommandHandler.h"
#include "Interface/EventHandler.h"

#include "DALib/DALib.h"
#include "Common/CmnMisc.h" // GetScreenShotPath
#include "DACOM/DACOM.h"
#include "NeuroNet/NNPause.h"              // NNPauseOpen (FUN_004a75c0)
#include "Render/IRenderPipeline.h"

#include <io.h>
#include <stdio.h>
#include <stdlib.h>

// Types and helpers local to this file.
namespace
{
    bool g_ClientQuitRequested = false; // DAT_0067ecbd (.bss)
    int g_ScreenShotCounter = 0;         // DAT_006679fc (.bss)

    // DAT_0067ea60: one vptr (005e6d20, single slot LAB_005b2440) -- the CEventHandler shape
    // FUN_00576410 calls through.
    class CMainCommandHandler : public CEventHandler
    {
    public:
        CMainCommandHandler();
        ~CMainCommandHandler();

        // LAB_005b2440 (thiscall, RET 4).
        bool OnEvent(unsigned msgID) override;

    };

    CMainCommandHandler::CMainCommandHandler()
    {
        // FUN_005b23c0: the ids are registered in this order through FUN_005760d0.
        static unsigned const IDS[5] = {USER_EXIT_GAME, USER_PAUSE, USER_RESET, USER_FULLSCREEN,
                                         USER_SCREEN_SHOT};
        for (unsigned index = 0; index < 5; ++index)
            RegisterEvent(IDS[index]);
    }

    CMainCommandHandler::~CMainCommandHandler()
    {
        // LAB_005b2550 -> FUN_00576010 runs through the CEventHandler base destructor.
    }

    bool CMainCommandHandler::OnEvent(unsigned msgID)
    {
        switch (msgID)
        {
        case USER_PAUSE:
            NNPauseOpen(); // FUN_004a75c0
            return true;
        case USER_RESET:
            // Consumed, nothing else.
            return true;
        case USER_EXIT_GAME:
            g_ClientQuitRequested = true;
            return true;
        case USER_SCREEN_SHOT:
            TakeClientScreenShot(); // FUN_00425170
            return true;
        default:
            // USER_FULLSCREEN (0x17) is registered but retail's switch sends it to the false arm,
            // like every unlisted id.
            return false;
        }
    }

    // LAB_005b23a0 (XC 0061013c) constructs it; the atexit LAB_005b2550 destroys it.
    CMainCommandHandler g_MainCommandHandler;
} // namespace

bool ClientQuitRequested()
{
    return g_ClientQuitRequested;
}

void SetClientQuitRequested(bool quit)
{
    g_ClientQuitRequested = quit;
}

int TakeClientScreenShot()
{
    // FUN_00425170.
    char shotDir[0x104];
    if (!GetScreenShotPath(shotDir))
        return -1;

    char fileName[0x80];
    char fullPath[0x104];
    do
    {
        g_ScreenShotCounter = g_ScreenShotCounter + 1;
        sprintf(fileName, "screen%d", g_ScreenShotCounter);
        _makepath(fullPath, nullptr, shotDir, fileName, "BMP");
    } while (_access(fullPath, 0) != -1);

    // Released whenever the out pointer is non-null, whatever QueryInterface answered.
    IRPTexture* texture = nullptr;
    IRenderPipeline* pipe = DALib::g_Pipeline;
    if (pipe->QueryInterface(Iids::g_RPTexture, reinterpret_cast<void**>(&texture)) == GR_OK)
        texture->PrintScreen(nullptr, fullPath);
    int const counter = g_ScreenShotCounter;
    if (texture != nullptr)
        texture->Release();
    return counter;
}
