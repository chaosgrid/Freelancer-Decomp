// The client's effect archetypes: VisEffect (an Alchemy effect with its textures), the beam and
// bolt archetypes, the Effect record that ties a visual, a sound and an LOD together, and the
// .ale file library behind them.
//
// Retail: freelancer.exe, Client\cmn\VisEffectArch.cpp, EffectArch.cpp and ALELib.cpp.

#pragma once

#include "Space/Effects/BeamEffect.h"

#include <windows.h>

#include <string>
#include <vector>

namespace Archetype
{
    struct CliMaterialEntry;
    struct ISound;
}

class INIReader;

// A VisEffect (Client\cmn\VisEffectArch.cpp): an Alchemy effect with its textures, held by
// value in g_VisEffects. Default state: both vectors empty, HasAlpha false, RefCount 0,
// ALEHandle -1. The ale name is held in a buffer rather than as a StringAlloc'd CacheString.
struct VisEffectArch
{
    // The StringAlloc'd nickname VisEffectLoadSection stores; "" until then.
    char const* Nickname = "";
    char AlchemyPath[MAX_PATH];      // "alchemy"
    unsigned long EffectCRC = 0;     // "effect_crc" bit pattern (may be negative in the ini)
    std::vector<std::string> Textures; // "textures", one per key
    bool HasAlpha = false;          // "has_alpha"
    int RefCount = 0;
    int ALEHandle = -1;              // ALELibLoad handle, -1 = not loaded
    // Archetype::ResolveMaterialEntry entries, one per resolved texture name.
    std::vector<Archetype::CliMaterialEntry*> TextureSlots;

    VisEffectArch() = default;
    // A VisEffect still referenced gives back its texture slots and its .ale use first. Runs
    // from the map's teardown at exit, so the material cache (MaterialLib.cpp) and the ALE
    // registry must still be alive then -- see the note on g_VisEffects.
    ~VisEffectArch();
    // Only ever built in place in g_VisEffects; a copy would release the same slots twice.
    VisEffectArch(VisEffectArch const&) = delete;
    VisEffectArch& operator=(VisEffectArch const&) = delete;

    // On the first reference (RefCount <= 0) the texture libraries are (re)resolved when their
    // count differs from the texture names, and the .ale is loaded through ALELibLoad. The
    // count goes up on every path. True only when this call loaded the .ale successfully.
    bool AddRef();

    // At zero: release every texture slot and the .ale (ALELibRelease), handle back to -1;
    // true only then.
    bool Release();

private:
    // Resolve one material-cache entry per texture name, in order;
    // false for an empty list.
    bool LoadTextures();
    // Archetype::ReleaseMaterialEntrySlot on every slot.
    void ReleaseTextures();
};

// Client\cmn\ALELib.cpp: .ale files by name (compared with stricmp), each with a use count and
// a handle from a counter that starts at 1.
// ALELibLoad: empty name -> -1; known name -> ++count, its handle; otherwise, with
// DALib::g_Alchemy present, open the file through DALib::g_DataFileSystem, DALib::g_Alchemy
// LoadNodeLibrary + DALib::g_FxEffectLibrary LoadALE, and register it with count 1 and a fresh
// handle. -1 on failure.
int ALELibLoad(char const* aleName);
// -1 for handle -1 or an unknown handle; otherwise --count (an ERROR FDUMP
// when it drops below zero) and the new count. Nothing is unloaded at zero.
int ALELibRelease(int handle);
// WinMain teardown: a WARNING FDUMP for every name whose count is still positive, then the registry emptied. Nothing is unloaded from
// Alchemy. Returns how many names were still in use.
int ALELibShutdown();

// An Effect record (EffectArch.cpp): ties a visual, a sound and a light together.
struct EffectArch
{
    int EffectType;                      // EffectTypeIndexFromName index
    unsigned NicknameID;                 // CreateID
    VisEffectArch* VisEffect;
    char const* VisEffectName;           // the found VisEffect's Nickname
    VisEffectArch* VisGeneric;
    BeamEffectArch* VisBeam;
    Archetype::ISound* SndEffect;        // LookupClientSoundArch result
    unsigned LgtEffectLen;
    char LgtEffect[0x20];
    float LgtRangeScale;
    float LgtTimeScale;
    float LgtRadius;
    unsigned char LgtColorR;
    unsigned char LgtColorG;
    unsigned char LgtColorB;
    unsigned char LgtColorA;
    // 'flags' in Merge's warning; EFFECT_ARCH_FLAG_LOOPING is the only bit set.
    unsigned char Flags;
    unsigned char FlagsHigh[3];          // the flags dword's upper bytes, always 0
    int RefCount;

    // EffectArch's constructor: only the fields below are written; LgtEffect past its first
    // byte stays as it was.
    void Construct();

    // EffectArch's destructor: with references still out, a warning, then every one of them
    // dropped.
    void Destruct();

    // The argument is never read. VisEffect through VisEffectArch::AddRef, SndEffect through
    // AcquireClientSoundArch, then ++RefCount.
    void AddRef(unsigned unusedArg);

    // VisEffect through VisEffectArch::Release, SndEffect through ReleaseClientSoundArch, then
    // --RefCount.
    void Release();

    // One INI value into an open [Effect] arch; true for
    // every key it knows (a failed lookup included), false otherwise.
    bool ParseValue(INIReader* reader);

    // A reload's copy of an [Effect] merged into the registered one: every field that differs
    // is warned about, then copied.
    void Merge(EffectArch const* incoming);

    // The colour bytes from LgtColorR on (R, G, B, A).
    unsigned char const* GetLgtColor() const { return &LgtColorR; }

private:
    // The four colour bytes as the one dword Merge compares and prints.
    unsigned ColorDword() const;
    // Flags and FlagsHigh as the one dword Merge compares and copies.
    unsigned FlagsDword() const;
};

// EffectArch::Flags bit 0: the [EffectType]'s run_time is below 0 (runs until stopped). The
// effect players hand it to the sound's SetLooping.
static unsigned char const EFFECT_ARCH_FLAG_LOOPING = 1;

// Called for the [Data] effects = key, with reload false. Binds the FX runtime once, then
// reads [Effect] (a new EffectArch into the registry; a repeated nickname is merged through
// EffectArch::Merge when reload is set, else warned about and dropped), [EffectLOD]
// (LoadEffectLODSection), [EffectType] (LoadEffectTypeSection), [VisEffect] and [BeamSpear] /
// [BeamBolt]. Returns how many EffectArchs the registry gained.
int EffectArchLoadINI(char const* path, bool reload);

// WinMain teardown: every registered EffectArch destroyed and freed, the registry emptied,
// then the FX runtime unbound.
void EffectArchShutdown();

VisEffectArch* FindVisEffectByNickname(char const* nickname);
BeamEffectArch* FindBeamEffectArchByNickname(char const* nickname);
// The EffectArch registered under *nicknameID, null when there is none. The key is taken by
// pointer; every caller passes the address of a CreateID value.
EffectArch* FindEffectArch(unsigned const* nicknameID);

