// The global key-command handler of the client and the flags it keeps: quit, pause, reset,
// full screen and screen shot, plus the screen shot writer.
//
// The handler is described in MainCommandHandler.h.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "MainCommandHandler.h"
#include "Interface/EventHandler.h"

#include "DALib/DALib.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "NeuroNet/NNPause.h"
#include "Render/IRenderPipeline.h"

#include <io.h>
#include <stdio.h>
#include <stdlib.h>

// Types and helpers local to this file.
namespace
{
    bool g_ClientQuitRequested = false;
    int g_ScreenShotCounter = 0;

    // The global key-command handler: a CEventHandler whose only function is OnEvent, which
    // DispatchKeyCommand calls through.
    class CMainCommandHandler : public CEventHandler
    {
    public:
        CMainCommandHandler();
        ~CMainCommandHandler();

        bool OnEvent(unsigned msgID) override;

    };

    // Retail: 0x005b23c0
    CMainCommandHandler::CMainCommandHandler()
    {
        // The ids are registered in this order.
        static unsigned const IDS[5] = {USER_EXIT_GAME, USER_PAUSE, USER_RESET, USER_FULLSCREEN,
                                         USER_SCREEN_SHOT};
        for (unsigned index = 0; index < 5; ++index)
            RegisterEvent(IDS[index]);
    }

    CMainCommandHandler::~CMainCommandHandler()
    {
        // The CEventHandler base destructor unregisters the ids.
    }

    // Retail: 0x005b2440
    bool CMainCommandHandler::OnEvent(unsigned msgID)
    {
        switch (msgID)
        {
        case USER_PAUSE:
            NNPauseOpen();
            return true;
        case USER_RESET:
            // Consumed, nothing else.
            return true;
        case USER_EXIT_GAME:
            g_ClientQuitRequested = true;
            return true;
        case USER_SCREEN_SHOT:
            TakeClientScreenShot();
            return true;
        default:
            // USER_FULLSCREEN is registered but the switch sends it to the false arm, like every
            // unlisted id.
            return false;
        }
    }

    // Constructed by a static initializer and destroyed at exit.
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

// Retail: 0x00425170
int TakeClientScreenShot()
{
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
