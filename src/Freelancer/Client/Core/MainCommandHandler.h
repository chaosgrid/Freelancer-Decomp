// Declarations of the quit flag and the screen shot function of the global key-command handler
// object that Main.cpp registers.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

// main.cpp's global key-command handler: its constructor registers USER_EXIT_GAME, USER_PAUSE,
// USER_RESET, USER_FULLSCREEN and USER_SCREEN_SHOT, OnEvent handles them, and the CEventHandler
// destructor unregisters them at exit.
//
// The object is a file-scope static in MainCommandHandler.cpp; nothing else calls into it.

// "Leave the session" flag. USER_EXIT_GAME sets it, as do the space state, the frame and the
// state machine; TickClientFrame (FrameTick.cpp) reads it: a set flag sends the frame to
// CLIENT_STATE_MENU (CIntroFocus) and is cleared there.
bool ClientQuitRequested();
void SetClientQuitRequested(bool quit);

// USER_SCREEN_SHOT: next free "<GetScreenShotPath>\screen<N>.BMP", then
// IRPTexture::PrintScreen(0, path). Returns the running shot counter, or -1 when
// GetScreenShotPath fails.
int TakeClientScreenShot();
