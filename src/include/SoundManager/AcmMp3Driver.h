// What SoundManager's WavLib and SoundStreamer share for MP3 sound: the dword chunks of a
// compressed WAVE file and the search for the MP3 ACM driver by its long name.
//
// Retail: one copy in each module: soundmanager.dll's WavLib (the chunk reader FUN_06ee8960, the
// enumeration callback LAB_06ee8c60, called from FUN_06ee8d00) and soundstreamer.dll (LoadWav
// FUN_06ef1560, the callback LAB_06ef3f10, called from FUN_06ef3fb0).

#pragma once

#include <windows.h>
#include <mmreg.h>
#include <msacm.h>
#include <aviriff.h>

#include <cstddef>
#include <cstring>

// A WAVE chunk whose payload is one dword: 'fact' (the sample count, taken when cb >= 4) and
// 'trim' (taken when cb == 4).
struct RiffDwordChunk
{
    RIFFCHUNK Header;   // +0x00
    DWORD Value;        // +0x08
};
static_assert(offsetof(RiffDwordChunk, Value) == 8, "dword chunk Value");
static_assert(sizeof(RiffDwordChunk) == 0xC, "dword chunk 0xC");

// The instance block handed to acmDriverEnum with AcmDriverSearchCallback: the long name to match
// and the id of the driver found (left as it was when none matches).
struct AcmDriverSearch
{
    const char* LongName;  // +0
    HACMDRIVERID DriverID; // +4
};

// ACMDRIVERENUMCB over an AcmDriverSearch: the first driver whose long name matches is stored and
// stops the enumeration (FALSE); TRUE keeps enumerating. A null block or name matches nothing.
inline BOOL CALLBACK AcmDriverSearchCallback(HACMDRIVERID driverID, DWORD_PTR instance, DWORD /*Support*/)
{
    AcmDriverSearch* search = reinterpret_cast<AcmDriverSearch*>(instance);
    if (search == nullptr || search->LongName == nullptr)
        return TRUE;
    ACMDRIVERDETAILSA details;
    details.cbStruct = 0x398;
    if (acmDriverDetailsA(driverID, &details, 0) != 0)
        return TRUE;
    // SOUND-ACM-DECODE-ONLY (docs/deviations.md): deviation, the decode-only codec is accepted
    // too. Owner-requested; remove only on owner instruction.
    if (std::strcmp(search->LongName, details.szLongName) != 0 &&
        std::strcmp(details.szLongName, "Fraunhofer IIS MPEG Layer-3 Codec (decode only)") != 0)
        return TRUE;
    search->DriverID = driverID;
    return FALSE;
}
