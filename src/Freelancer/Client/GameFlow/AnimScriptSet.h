// The named-script table a CRoomObject keeps for its DALib::g_Anim script: the script names of a
// mesh and their durations.
//
// CRoomRuntime and CObjectProp each hold one; the mesh loader fills it from the .cmp's own
// file system.
//
// Retail: freelancer.exe, no source path string of its own.

#pragma once

#include "EngBase/IEngineInstance.h"

// The names (MallocStrcpy copies) and durations of one animation script. Script is the script
// handle (-1 = none), LoadScript the script being enumerated (only valid inside Load) and
// FillCursor the fill position.
struct AnimScriptSet
{
    int Count;
    char** Names;
    float* Durations;
    unsigned long Script;
    unsigned long LoadScript;
    int FillCursor;

    // Zeroes the table and sets both handles to -1.
    void Init();
    // The same stores as Init.
    void Reset();
    // Frees every name and both arrays and closes the script.
    void Destroy();
    // The index of the name equal to name (strcmp), or -1.
    int Find(char const* name) const;
    // Takes newScript and, when it is not -1, counts its names, allocates both arrays and fills
    // them with the names and their durations. Returns Count.
    int Load(unsigned long newScript);
    // Plays Names[index] of Script on root (PlayScript).
    unsigned long Play(InstanceIndex root, int index);
};

// Stops the playback *playback, destroys it and sets it to -1. Nothing when it is already -1.
void AnimScriptSetStopPlayback(unsigned long* playback);
