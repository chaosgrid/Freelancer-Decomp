// The client's effect archetypes: m_VisEffect (an Alchemy effect with its textures), the beam and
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

// Retail m_VisEffect (Client\cmn\VisEffectArch.cpp), 0x38 bytes, held by value in the map
// DAT_00667df0. Default state from the map's node build (FUN_0042eaa0):
// both vectors empty, has_alpha 0, RefCount 0, m_ALEHandle -1. Retail offsets in the comments;
// the port's layout is its own (no VC6 ABI), and the ale name is held in a buffer rather than
// as a StringAlloc'd CacheString.
struct VisEffectArch
{
    // +0x00  CacheString: the StringAlloc'd nickname FUN_0042dc40 stores; the node build clears
    // it first (the port's "").
    char const* m_Nickname = "";
    char m_AlchemyPath[MAX_PATH];      // +0x08  "alchemy", StringAlloc'd
    unsigned long m_EffectCRC = 0;     // +0x04  "effect_crc" bit pattern (may be negative in source)
    std::vector<std::string> m_Textures; // +0x0c..+0x18  "textures", one per key
    bool m_HasAlpha = false;          // +0x1c  bit 0, "has_alpha"
    int m_RefCount = 0;                // +0x20
    int m_ALEHandle = -1;              // +0x24  FUN_00401160 handle, -1 = not loaded
    std::vector<Archetype::CliMaterialEntry*> m_TextureSlots; // +0x28..+0x34  FUN_0041aa50 entries

    VisEffectArch() = default;
    // FUN_0042edb0 (the map node pair's destructor, m_VisEffect at pair + 4): a m_VisEffect still
    // referenced gives back its texture slots and its .ale use first. Runs from the map's
    // teardown (atexit LAB_0042d920 in retail), so the material cache (MaterialLib.cpp) and
    // the ALE registry must still be alive then -- see the note on g_VisEffects.
    ~VisEffectArch();
    // Only ever built in place in g_VisEffects; a copy would release the same slots twice.
    VisEffectArch(VisEffectArch const&) = delete;
    VisEffectArch& operator=(VisEffectArch const&) = delete;

    // FUN_0042e080 (thiscall) -- VisEffectArch AddRef. On the first reference (RefCount <= 0) the
    // texture libraries are (re)resolved when their count differs from the texture names, and the
    // .ale is loaded through FUN_00401160. The count goes up on every path. True only when this call
    // loaded the .ale successfully.
    bool AddRef();

    // FUN_0042e160 (thiscall) -- VisEffectArch Release. At zero: release every texture slot
    // (FUN_0041b030) and the .ale (FUN_00401300), handle back to -1; true only then.
    bool Release();

private:
    // FUN_0042e1d0 (thiscall) -- resolve one material-cache entry per texture name, in order;
    // false for an empty list.
    bool LoadTextures();
    // Inlined in FUN_0042e080 and FUN_0042e160: FUN_0041b030 on every slot.
    void ReleaseTextures();
};

// Client\cmn\ALELib.cpp: .ale files by name (map DAT_00616440, compared with stricmp), each
// with a use count and the handle handed out from DAT_006101d0 (starts at 1).
// FUN_00401160 -- empty name -> -1; known name -> ++count, its handle; otherwise, with
// DALib::g_Alchemy present, open the file through DALib::g_Data, g_Alchemy LoadNodeLibrary +
// g_FxEffectLibrary LoadALE, and register it with count 1 and a fresh handle. -1 on failure.
int ALELibLoad(char const* aleName);
// FUN_00401300 -- -1 for handle -1 or an unknown handle; otherwise --count (an ERROR FDUMP
// when it drops below zero) and the new count. Nothing is unloaded at zero.
int ALELibRelease(int handle);
// FUN_00401380 (ALELib::Shutdown, WinMain teardown) -- a WARNING FDUMP for every
// name whose count is still positive, then the registry emptied. Nothing is unloaded from
// Alchemy. Returns how many names were still in use.
int ALELibShutdown();

// Retail Effect record (EffectArch.cpp) — operator_new(0x58) in FUN_0040eac0.
struct EffectArch
{
private:
    int m_EffectType;                      // +0x00  EFT_* index
    unsigned m_NicknameID;                 // +0x04  CreateID
    VisEffectArch* m_VisEffect;           // +0x08
    char const* m_VisEffectName;           // +0x0C  CacheString: the found m_VisEffect's first field
    VisEffectArch* m_VisGeneric;          // +0x10
    BeamEffectArch* m_VisBeam;            // +0x14
    Archetype::ISound* m_SndEffect;        // +0x18  SoundArch* (LookupClientSoundArch / FUN_0042ae40)
    unsigned m_LgtEffectLen;               // +0x1C
    char m_LgtEffect[0x20];                // +0x20
    float m_LgtRangeScale;                 // +0x40
    float m_LgtTimeScale;                  // +0x44
    float m_LgtRadius;                     // +0x48
    unsigned char m_LgtColorR;             // +0x4C
    unsigned char m_LgtColorG;             // +0x4D
    unsigned char m_LgtColorB;             // +0x4E
    unsigned char m_LgtColorA;             // +0x4F
    unsigned char m_Flags;                 // +0x50  retail 'flags' (FUN_0040e6e0's warning);
                                         // EFFECT_ARCH_FLAG_LOOPING is the only bit set
    unsigned char m_FlagsHigh[3];          // +0x51  the flags dword's upper bytes, always 0
    int m_RefCount;                        // +0x54

public:
    // FUN_0040e250 (thiscall) -- EffectArch's constructor (also inlined in FUN_0040eac0): only
    // the fields below are written; +0x21..+0x3f stay as they were.
    void Construct();

    // FUN_0040e2a0 (thiscall) -- EffectArch's destructor (inlined in FUN_0040eac0 and
    // FUN_0040ef30): with references still out, a warning, then every one of them dropped.
    void Destruct();

    // FUN_0040e960 (thiscall, RET 4; the stack argument is never read) -- EffectArch::AddRef:
    // m_VisEffect +0x08 through FUN_0042e080, SoundArch +0x18 through its slot 3 (+0x0c), then
    // ++RefCount (+0x54).
    void AddRef(unsigned unusedArg);

    // FUN_0040e990 (thiscall) -- EffectArch::Release: m_VisEffect through FUN_0042e160, SoundArch
    // through slot 4 (+0x10), then --RefCount.
    void Release();

    // FUN_0040e300 (thiscall, RET 4) -- one INI value into an open [Effect] arch; true for
    // every key it knows (a failed lookup included), false otherwise.
    bool ParseValue(INIReader* reader);

    // FUN_0040e6e0 (thiscall on the registered arch, RET 4) -- a reload's copy of an [Effect]
    // merged into the registered one: every field that differs is warned about, then copied.
    void Merge(EffectArch const* incoming);

    int GetEffectType() const { return m_EffectType; }
    unsigned GetNicknameID() const { return m_NicknameID; }
    VisEffectArch* GetVisEffect() const { return m_VisEffect; }
    VisEffectArch* GetVisGeneric() const { return m_VisGeneric; }
    BeamEffectArch* GetVisBeam() const { return m_VisBeam; }
    Archetype::ISound* GetSndEffect() const { return m_SndEffect; }
    void SetSndEffect(Archetype::ISound* sndEffect) { m_SndEffect = sndEffect; }
    unsigned GetLgtEffectLen() const { return m_LgtEffectLen; }
    char const* GetLgtEffect() const { return m_LgtEffect; }
    float GetLgtRangeScale() const { return m_LgtRangeScale; }
    float GetLgtTimeScale() const { return m_LgtTimeScale; }
    float GetLgtRadius() const { return m_LgtRadius; }
    unsigned char GetLgtColorR() const { return m_LgtColorR; }
    unsigned char GetLgtColorG() const { return m_LgtColorG; }
    unsigned char GetLgtColorB() const { return m_LgtColorB; }
    // The colour bytes from m_LgtColorR on (R, G, B, A).
    unsigned char const* GetLgtColor() const { return &m_LgtColorR; }
    unsigned char GetFlags() const { return m_Flags; }

private:
    // The four bytes +0x4c..+0x4f as the one dword FUN_0040e6e0 compares and prints.
    unsigned ColorDword() const;
    // The dword +0x50..+0x53 FUN_0040e6e0 compares and copies.
    unsigned FlagsDword() const;
};

// EffectArch::Flags bit 0: the [m_EffectType]'s run_time is below 0 (runs until stopped). The
// effect players hand it to the sound's SetLooping.
static unsigned char const EFFECT_ARCH_FLAG_LOOPING = 1;

// FUN_0040eac0 (cdecl Path, bReload; caller the [Data] effects = key, with 0) --
// binds the g_FXRuntime once (FUN_0042e290), then reads [Effect] (new EffectArch into the
// DAT_006164b0 registry; a repeated nickname is merged through FUN_0040e6e0 when bReload,
// else warned about and dropped), [EffectLOD] (FUN_0042dae0), [m_EffectType] (FUN_004fd5a0),
// [m_VisEffect] (FUN_0042dc40) and [BeamSpear] / [BeamBolt] (FUN_0042e850). Returns how many
// EffectArchs the registry gained.
int EffectArchLoadINI(char const* path, bool reload);

// FUN_0040ef30 (WinMain teardown) -- every registered EffectArch destroyed and
// freed, the registry emptied, then FUN_0042e2f0 unbinds the g_FXRuntime.
void EffectArchShutdown();

VisEffectArch* FindVisEffectByNickname(char const* nickname);
BeamEffectArch* FindBeamEffectArchByNickname(char const* nickname);
// FUN_0040f080 (cdecl) -- the EffectArch registered under *NicknameId (retail std::map
// DAT_006164b0 lower_bound + key compare), null when there is none. Retail takes the key by
// pointer; every caller passes the address of a CreateID value.
EffectArch* FindEffectArch(unsigned const* nicknameID);

