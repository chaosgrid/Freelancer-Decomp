// Declarations of the quit flag and the screen shot function of the global key-command handler
// object that main.cpp registers.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

// main.cpp's global key-command handler (retail object DAT_0067ea60, vftable 005e6d20):
//
//   LAB_005b23a0  static initializer (XC entry 0061013c): FUN_005b23c0 ctor + atexit LAB_005b2550
//   FUN_005b23c0  ctor -- registers USER_EXIT_GAME 0xc5, USER_PAUSE 0x14, USER_RESET 0x15,
//                 USER_FULLSCREEN 0x17, USER_SCREEN_SHOT 0xcb through FUN_005760d0
//   LAB_005b2440  vt[0] OnCommand(MsgId) -- the switch below
//   LAB_005b2550  atexit -> thunk_FUN_00576010 (Event::Handler dtor: unregister)
//
// The object is a file-scope static in main_command_handler.cpp; nothing else calls into it.

// DAT_0067ecbd -- "leave the session" flag. USER_EXIT_GAME sets it, as do the space state, the
// frame and the state machine; the frame function FUN_005b2890 reads it: a set flag sends the
// frame to state 6 (IntroFocus) and is cleared there (TickClientFrame, client_frame_tick.cpp).
bool ClientQuitRequested();
void SetClientQuitRequested(bool bQuit);

// FUN_00425170 -- USER_SCREEN_SHOT: next free "<GetScreenShotPath>\screen<N>.BMP", then
// IRPTexture::PrintScreen(0, path). Returns the running shot counter (DAT_006679fc), or -1 when
// GetScreenShotPath fails.
int TakeClientScreenShot();
