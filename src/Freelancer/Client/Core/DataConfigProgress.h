// The client's own pass over freelancer.ini after DataConfig::startup, and the intro.ini state.
//
// It reads the [Data] keys that Common.dll leaves to the client (fonts, rich_fonts, sounds,
// voices, effects, effect_shapes, debris, intro, HUD, igraph), the [Resources] DLLs, then
// audio\SoundCFG.ini, and calls the intro.ini [Images] reader. The progress object of
// DataConfig::startup itself is not here: it is InitializeEngine's CDataConfigPump
// (Core/EngineInit.cpp).
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

#include <windows.h>

// One intro.ini string field: {length, text}. LoadIntroConfigFromINI hands CopyBoundedString a
// capacity of 0x40 and stores the returned length in front of the text; a null value stores
// length 0 and a zero first byte.
struct IntroPathString
{
    unsigned Length;
    char Text[0x44];  // CopyBoundedString capacity 0x40
};

// [Images] of intro.ini. The original keeps these as separate globals; here they are grouped.
// ScreenType/ScreenExit/ScreenReset/Screen are write-only: each is stored by the parse, zeroed at
// start-up and cleared at exit, and nothing reads it, so nothing here may consume them either.
struct IntroConfigState
{
    IntroPathString TGAPath;     // "TgaPath"
    IntroPathString ScreenType;  // "ScreenType"
    IntroPathString ScreenExit;  // "ScreenExit"
    IntroPathString ScreenReset; // "ScreenReset"
    IntroPathString Screen[4];   // "Screen1".."Screen4"
    // After a successful parse "FRONT_freelancerlogo.tga" (bounded at 0x3f chars) is copied
    // here; the title screen loads it.
    IntroPathString Logo;
    // (rand() * 3) >> 15 after a successful parse; CIntroFocus::Init picks Intro1_Base /
    // Intro2_Base / Intro3_Base from it.
    int IntroBasePick;
    // Starts true; only a "bDrawScripts" key rewrites it.
    bool DrawScripts;
};

IntroConfigState const* GetIntroConfigState();

// InitializeEngine passes g_Display.INIPath. Always true.
bool LoadClientINIData(char const* iniPath);
