// Loader and registries of the effect archetypes: the VisEffect, beam and Effect sections of
// the effects ini files, with lookup by nickname and by effect type.
//
// The structures are declared in VisEffectArch.h.
//
// Retail: freelancer.exe, Client\cmn\VisEffectArch.cpp, EffectArch.cpp and ALELib.cpp.

#include "VisEffectArch.h"

#include "Alchemy/Alchemy.h"
#include "Common/CliArch.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Space/Effects/EffectTypes.h"
#include "Common/Audio/ClientSoundArch.h"
#include "ReadFile/ReadFile.h"
#include "Port/TextOrEmpty.h"

#include <map>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// Defined below; used by BeamArchFindOrInsert / LoadEffectSection.
BeamEffectArch* FindBeamEffectArchByNickname(char const* nickname);
VisEffectArch* FindVisEffectByNickname(char const* nickname);
EffectArch* FindEffectArch(unsigned const* nicknameID);

// Types and helpers local to this file.
namespace
{
    static const float COLOR_SCALE = 0.003921569f; // 1/255
    static const float BRIGHT_MIN = 0.01f;
    static const unsigned BRIGHT_MIN_BITS = 0x3c23d70a; // 0.01f
    static const unsigned ONE_BITS = 0x3f800000;       // 1.0f

    // The EffectArch registry, keyed by the nickname's CreateID (unsigned compare), holding
    // operator-new'd EffectArchs.
    std::map<unsigned, EffectArch*> g_EffectArchs;

    // Set by VisEffectBindFXRuntime once the FX runtime is bound, cleared by
    // VisEffectUnbindFXRuntime.
    bool g_FXRuntimeBound = false;

    char const g_EffectArchCpp[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\EffectArch.cpp";

    // The nickname id as IDString::GetString formats it.
    char const* EffectArchNickname(EffectArch const* arch)
    {
        IDString name;
        name.ID = arch->NicknameID;
        return name.GetString();
    }

    // Client\cmn\ALELib.cpp. The map is ordered by stricmp; its value is { use count, handle }.
    struct ALENameLess
    {
        bool operator()(std::string const& a, std::string const& b) const
        {
            return _stricmp(a.c_str(), b.c_str()) < 0;
        }
    };

    struct ALELibEntry
    {
        int RefCount;
        int Handle;
    };

    std::map<std::string, ALELibEntry, ALENameLess> g_ALELib;
    int g_ALELibNextHandle = 1;                                 // starts at 1

    // Client\cmn\VisEffectArch.cpp's VisEffect map. The original keys it by the StringAlloc'd
    // nickname POINTER; StringAlloc(text, false) interns through Common's stricmp-ordered
    // StringCache, so two keys are one entry exactly when their texts are stricmp-equal. The
    // port keys the map by the text under the same stricmp, which gives the same entries and
    // lookups. Only the iteration order differs, and only the exit teardown walks it.
    // Teardown order as in the original: g_ALELib (above in this file) and the material cache
    // (MaterialLib.cpp, linked before this file -- see the note in freelancer.vcxproj) are
    // built first, so both outlive this map, whose ~VisEffectArch releases through them.
    std::map<std::string, VisEffectArch, ALENameLess> g_VisEffects;

    // The BeamSpear / BeamBolt map, the same shape: the original keys it by the StringAlloc'd
    // nickname pointer, a new value starting from BeamEffectArch::InitDefaults. Keyed here by
    // the text under stricmp for the reason given on g_VisEffects.
    std::map<std::string, BeamEffectArch, ALENameLess> g_BeamArches;

    void CopyZ(char* dest, int destChars, char const* src)
    {
        if (dest == nullptr || destChars <= 0)
            return;
        if (src == nullptr)
        {
            dest[0] = '\0';
            return;
        }
        strncpy(dest, src, (size_t)(destChars - 1));
        dest[destChars - 1] = '\0';
    }

    // 5-char retail strncmp style (counts down including NUL for short words).
    bool Match5(char const* value, char const* literal)
    {
        if (value == nullptr || literal == nullptr)
            return false;
        int remain = 5;
        char const* a = value;
        char const* b = literal;
        bool equal = true;
        while (remain != 0)
        {
            remain -= 1;
            equal = (*a == *b);
            if (!equal)
                break;
            a += 1;
            b += 1;
        }
        return equal;
    }

    void WriteRGB255(float* dest, float r, float g, float b)
    {
        dest[0] = r * COLOR_SCALE;
        dest[1] = g * COLOR_SCALE;
        dest[2] = b * COLOR_SCALE;
    }

    // Retail: 0x0042ed30
    BeamEffectArch* BeamArchFindOrInsert(char const* nickname)
    {
        // The map's operator[] with InitDefaults defaults. An existing entry is returned
        // untouched.
        std::map<std::string, BeamEffectArch, ALENameLess>::iterator found =
            g_BeamArches.find(std::string(nickname));
        if (found != g_BeamArches.end())
            return &found->second;
        BeamEffectArch defaults;
        defaults.InitDefaults();
        std::pair<std::map<std::string, BeamEffectArch, ALENameLess>::iterator, bool> inserted =
            g_BeamArches.insert(
                std::pair<std::string const, BeamEffectArch>(std::string(nickname), defaults));
        return &inserted.first->second;
    }

    // One [BeamSpear] / [BeamBolt] section; both headers reach it from one call in
    // EffectArchLoadINI. Returns whether an arch was selected.
    // Retail: 0x0042e850
    bool LoadBeamSection(INIReader* reader)
    {
        BeamEffectArch* current = nullptr;
        bool haveValue = reader->ReadValue();
        while (haveValue)
        {
            if (reader->IsValue("nickname"))
            {
                char* const nick = StringAlloc(reader->GetValueString(), false);
                current = BeamArchFindOrInsert(nick);
                current->Nickname = nick;
                // Any other header leaves SegmentMode as it was.
                if (reader->IsHeader("BeamSpear"))
                    current->SegmentMode = BeamEffectArch::SEGMENT_SPEAR;
                else if (reader->IsHeader("BeamBolt"))
                    current->SegmentMode = BeamEffectArch::SEGMENT_BOLT;
            }
            else if (current != nullptr)
            {
                current->ParseValue(reader);
            }
            haveValue = reader->ReadValue();
        }
        if (current != nullptr)
            current->Clamp();
        return current != nullptr;
    }

    // Formats into a 0x2000-byte buffer and hands the text to INIReader::LogLink.
    void EffectArchLogLink(INIReader* reader, char const* format, char const* a, char const* b)
    {
        char buffer[0x2000];
        _snprintf(buffer, sizeof(buffer), format, a, b);
        reader->LogLink(buffer);
    }

    // EffectArchLoadINI's [Effect] branch.
    void LoadEffectSection(INIReader* reader, bool reload)
    {
        // Construct inlined (a failed new leaves a null arch, which the value loop then writes
        // through, as in the original).
        EffectArch* const arch = static_cast<EffectArch*>(operator new(sizeof(EffectArch)));
        if (arch != nullptr)
            arch->Construct();

        while (reader->ReadValue())
            arch->ParseValue(reader);

        std::pair<std::map<unsigned, EffectArch*>::iterator, bool> const inserted =
            g_EffectArchs.insert(std::make_pair(arch->NicknameID, arch));
        if (inserted.second)
            return;

        if (reload)
        {
            inserted.first->second->Merge(arch);
        }
        else
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: [Effect] nickname = %s value is not unique. Aborted "
                  "second version.",
                  g_EffectArchCpp, 0xfc, EffectArchNickname(arch));
        }

        if (arch != nullptr)
        {
            arch->Destruct();
            operator delete(arch);
        }
    }

    // Once (g_FXRuntimeBound), with an FX runtime: BindUnknown and BindAlchemy get
    // DALib::g_Alchemy, BindEffectLibrary gets DALib::g_FxEffectLibrary.
    // Retail: 0x0042e290
    void VisEffectBindFXRuntime()
    {
        if (g_FXRuntimeBound)
            return;
        g_FXRuntimeBound = true;
        if (DALib::g_FxRuntime == nullptr)
            return;
        DALib::g_FxRuntime->BindUnknown(DALib::g_Alchemy);
        DALib::g_FxRuntime->BindAlchemy(DALib::g_Alchemy);
        DALib::g_FxRuntime->BindEffectLibrary(DALib::g_FxEffectLibrary);
    }

    // DALib::g_Alchemy->ClearNodeLibrary and DALib::g_FxEffectLibrary->ClearEffects, each
    // when present; the bind latch drops.
    // Retail: 0x0042e2f0
    void VisEffectUnbindFXRuntime()
    {
        if (DALib::g_Alchemy != nullptr)
            DALib::g_Alchemy->ClearNodeLibrary();
        if (DALib::g_FxEffectLibrary != nullptr)
            DALib::g_FxEffectLibrary->ClearEffects();
        g_FXRuntimeBound = false;
    }

    // One [VisEffect] section: "nickname" selects the entry (find-or-insert in g_VisEffects);
    // every other key goes to the selected entry, and keys before the first nickname are
    // dropped. Returns whether an entry was selected; the one caller drops it.
    // Retail: 0x0042dc40
    bool VisEffectLoadSection(INIReader* reader)
    {
        VisEffectArch* entry = nullptr;

        bool haveValue = reader->ReadValue();
        while (haveValue)
        {
            if (reader->IsValue("nickname"))
            {
                // Find or insert; the nickname is stored either way.
                char const* const nick = StringAlloc(reader->GetValueString(), false);
                entry = &g_VisEffects[std::string(nick)];
                entry->Nickname = nick;
            }
            else if (entry != nullptr)
            {
                // The first matching key wins.
                if (reader->IsValue("effect_crc"))
                {
                    entry->EffectCRC = (unsigned long)reader->GetValueInt(0);
                }
                else if (reader->IsValue("has_alpha"))
                {
                    entry->HasAlpha = reader->GetValueBool(0);
                }
                else if (reader->IsValue("alchemy"))
                {
                    // Retail stores a StringAlloc'd pointer; the port copies at most
                    // MAX_PATH-1 characters, and longer paths cannot be opened by either.
                    CopyZ(entry->AlchemyPath, MAX_PATH, reader->GetValueString());
                }
                else if (reader->IsValue("textures"))
                {
                    char const* const texture = reader->GetValueString();
                    entry->Textures.push_back(std::string(TextOrEmpty(texture)));
                }
            }
            haveValue = reader->ReadValue();
        }
        return entry != nullptr;
    }
} // namespace

unsigned EffectArch::ColorDword() const
{
    return ((unsigned)LgtColorA << 24) |
           ((unsigned)LgtColorB << 16) |
           ((unsigned)LgtColorG << 8) |
           (unsigned)LgtColorR;
}

unsigned EffectArch::FlagsDword() const
{
    return (unsigned)Flags |
           ((unsigned)FlagsHigh[0] << 8) |
           ((unsigned)FlagsHigh[1] << 16) |
           ((unsigned)FlagsHigh[2] << 24);
}

// Retail: 0x0040eac0
int EffectArchLoadINI(char const* path, bool reload)
{
    VisEffectBindFXRuntime();

    // The answer is the growth of g_EffectArchs.
    size_t const oldCount = g_EffectArchs.size();

    INIReader reader;
    if (reader.Open(path, false) && reader.ReadHeader())
    {
        do
        {
            // The section headers in retail's test order.
            if (reader.IsHeader("Effect"))
            {
                LoadEffectSection(&reader, reload);
            }
            else if (reader.IsHeader("EffectLOD"))
            {
                LoadEffectLODSection(&reader);
            }
            else if (reader.IsHeader("EffectType"))
            {
                LoadEffectTypeSection(&reader);
            }
            else if (reader.IsHeader("VisEffect"))
            {
                VisEffectLoadSection(&reader);
            }
            else if (reader.IsHeader("BeamSpear") || reader.IsHeader("BeamBolt"))
            {
                // LoadBeamSection reads the kind from the header itself.
                LoadBeamSection(&reader);
            }
        } while (reader.ReadHeader());
    }

    return (int)(g_EffectArchs.size() - oldCount);
}

// Retail: 0x0040e250
void EffectArch::Construct()
{
    EffectType = 0;
    NicknameID = 0;
    VisEffect = nullptr;
    VisEffectName = nullptr;
    VisGeneric = nullptr;
    VisBeam = nullptr;
    SndEffect = nullptr;
    LgtEffectLen = 0;
    LgtEffect[0] = '\0';
    LgtRangeScale = 1.0f;
    LgtTimeScale = 1.0f;
    LgtRadius = 0.0f;
    LgtColorR = 0xff;
    LgtColorG = 0xff;
    LgtColorB = 0xff;
    LgtColorA = 0xff;
    Flags = 0;
    FlagsHigh[0] = 0;
    FlagsHigh[1] = 0;
    FlagsHigh[2] = 0;
    RefCount = 0;
}

// Retail: 0x0040e2a0
void EffectArch::Destruct()
{
    int dangling = RefCount;
    if (dangling <= 0)
        return;
    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: Destroying effect archetype (%s) with %d dangling references. "
          "See SSTEVENS",
          g_EffectArchCpp, 0x25, EffectArchNickname(this), dangling);
    while (dangling > 0)
    {
        Release();
        --dangling;
    }
}

// One INI value into an open [Effect] arch; true for every key it knows (a failed lookup
// included), false otherwise.
// Retail: 0x0040e300
bool EffectArch::ParseValue(INIReader* reader)
{
    if (reader->IsValue("nickname"))
    {
        NicknameID = CreateID(reader->GetValueString());
        return true;
    }
    if (reader->IsValue("effect_type"))
    {
        // EffectTypeIndexFromName into EffectType; EFFECT_TYPE_COUNT (unknown): LogLink("") and
        // an error.
        int const typeIndex = EffectTypeIndexFromName(reader->GetValueString());
        EffectType = typeIndex;
        if (typeIndex == EFFECT_TYPE_COUNT)
        {
            reader->LogLink("");
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_EffectArchCpp, 0x3a,
                  "unknown effect type");
            return true;
        }
        // No info -> an error naming the index.
        EffectTypeInfo const* const info = EffectTypeInfoByIndex(typeIndex);
        if (info == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: EffectTypeInfo missing for EffectType (%d)",
                  g_EffectArchCpp, 0x47, EffectType);
            return true;
        }
        // An unordered run_time clears the bit.
        if (info->RunTime < 0.0f)
            Flags = (unsigned char)(Flags | EFFECT_ARCH_FLAG_LOOPING);
        else
            Flags = (unsigned char)(Flags & ~EFFECT_ARCH_FLAG_LOOPING);
        return true;
    }
    // A hit also copies the VisEffect's nickname into VisEffectName.
    if (reader->IsValue("vis_effect"))
    {
        char const* const name = StringAlloc(reader->GetValueString(), false);
        VisEffect = FindVisEffectByNickname(name);
        if (VisEffect != nullptr)
            VisEffectName = VisEffect->Nickname;
        if (VisEffect == nullptr)
        {
            EffectArchLogLink(reader, "[Effect] %s couldn't find [VisEffect] %s.",
                              EffectArchNickname(this), name);
        }
        return true;
    }
    // A miss reports the same [VisEffect] text (retail jumps back into vis_effect's test).
    if (reader->IsValue("vis_generic"))
    {
        char const* const name = StringAlloc(reader->GetValueString(), false);
        VisGeneric = FindVisEffectByNickname(name);
        if (VisGeneric == nullptr)
        {
            EffectArchLogLink(reader, "[Effect] %s couldn't find [VisEffect] %s.",
                              EffectArchNickname(this), name);
        }
        return true;
    }
    if (reader->IsValue("vis_beam"))
    {
        char const* const name = StringAlloc(reader->GetValueString(), false);
        VisBeam = FindBeamEffectArchByNickname(name);
        if (VisBeam == nullptr)
        {
            EffectArchLogLink(reader, "[Effect] %s couldn't find [VisBeam] %s.",
                              EffectArchNickname(this), name);
        }
        return true;
    }
    if (reader->IsValue("snd_effect"))
    {
        char const* const name = reader->GetValueString();
        IDString soundID;
        soundID.ID = CreateID(name);
        SndEffect = LookupClientSoundArch(&soundID);
        if (SndEffect == nullptr)
        {
            char const* const soundText = soundID.GetString();
            EffectArchLogLink(reader, "[Effect] %s couldn't find [Sound] %s.",
                              EffectArchNickname(this), soundText);
        }
        return true;
    }
    // At most 0x1f characters.
    if (reader->IsValue("lgt_effect"))
    {
        char const* const name = reader->GetValueString();
        if (name == nullptr)
        {
            LgtEffectLen = 0;
            LgtEffect[0] = '\0';
            return true;
        }
        size_t len = strlen(name);
        if (len >= 0x20)
            len = 0x1f;
        memcpy(LgtEffect, name, len);
        LgtEffect[len] = '\0';
        LgtEffectLen = (unsigned)len;
        return true;
    }
    if (reader->IsValue("lgt_range_scale"))
    {
        LgtRangeScale = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("lgt_time_scale"))
    {
        LgtTimeScale = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("lgt_radius"))
    {
        LgtRadius = reader->GetValueFloat(0);
        return true;
    }
    if (!reader->IsValue("lgt_color"))
        return false;

    // Three floats truncated to integers; only the low bytes are kept.
    LgtColorR = (unsigned char)(long)reader->GetValueFloat(0);
    LgtColorG = (unsigned char)(long)reader->GetValueFloat(1);
    LgtColorB = (unsigned char)(long)reader->GetValueFloat(2);
    return true;
}

// A reload's copy of an [Effect] merged into the registered one: every field that differs is
// warned about, then copied.
// Retail: 0x0040e6e0
void EffectArch::Merge(EffectArch const* incoming)
{
    // The new VisEffect is named by its ale name, "NULL" without one.
    if (incoming->VisEffect != VisEffect)
    {
        char const* const newName =
            incoming->VisEffect != nullptr ? incoming->VisEffect->AlchemyPath : "NULL";
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s: 'vis_effect' changed to %s",
              g_EffectArchCpp, 0x89, EffectArchNickname(this), newName);
        VisEffect = incoming->VisEffect;
        VisEffectName = incoming->VisEffectName;
    }

    // The pointer is copied; nothing is acquired.
    if (incoming->SndEffect != SndEffect)
    {
        char const* const newName =
            incoming->SndEffect != nullptr
                ? incoming->SndEffect->GetFileName()
                : "NULL";
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s: 'snd_effect' changed to %s",
              g_EffectArchCpp, 0x93, EffectArchNickname(this), newName);
        SndEffect = incoming->SndEffect;
    }

    // Retail prints the old light name where the other messages print the arch nickname.
    if (strcmp(LgtEffect, incoming->LgtEffect) != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s: 'lgt_effect.name' changed to %s.",
              g_EffectArchCpp, 0x97, LgtEffect, incoming->LgtEffect);
        size_t len = strlen(incoming->LgtEffect);
        if (len >= 0x20)
            len = 0x1f;
        memmove(LgtEffect, incoming->LgtEffect, len);
        LgtEffect[len] = '\0';
        LgtEffectLen = (unsigned)len;
    }

    // An unordered pair counts as changed.
    if (incoming->LgtRangeScale != LgtRangeScale)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: %.2f: 'lgt_effect.range_scale' changed to %.2f.",
              g_EffectArchCpp, 0x98, (double)LgtRangeScale,
              (double)incoming->LgtRangeScale);
        LgtRangeScale = incoming->LgtRangeScale;
    }
    if (incoming->LgtTimeScale != LgtTimeScale)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: %.2f: 'lgt_effect.time_scale' changed to %.2f.",
              g_EffectArchCpp, 0x99, (double)LgtTimeScale,
              (double)incoming->LgtTimeScale);
        LgtTimeScale = incoming->LgtTimeScale;
    }

    unsigned const oldColor = ColorDword();
    unsigned const newColor = incoming->ColorDword();
    if (newColor != oldColor)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %x: 'lgt_color_value' changed to %x.",
              g_EffectArchCpp, 0x9b, oldColor, newColor);
        LgtColorR = incoming->LgtColorR;
        LgtColorG = incoming->LgtColorG;
        LgtColorB = incoming->LgtColorB;
        LgtColorA = incoming->LgtColorA;
    }

    if (incoming->LgtRadius != LgtRadius)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %2.f: 'lgt_radius' changed to %2.f.",
              g_EffectArchCpp, 0x9c, (double)LgtRadius,
              (double)incoming->LgtRadius);
        LgtRadius = incoming->LgtRadius;
    }

    unsigned const oldFlags = FlagsDword();
    unsigned const newFlags = incoming->FlagsDword();
    if (newFlags == oldFlags)
        return;

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %x: 'flags' changed to %x.", g_EffectArchCpp,
          0x9e, oldFlags, newFlags);
    Flags = incoming->Flags;
    FlagsHigh[0] = incoming->FlagsHigh[0];
    FlagsHigh[1] = incoming->FlagsHigh[1];
    FlagsHigh[2] = incoming->FlagsHigh[2];
}

// Retail: 0x0040ef30
void EffectArchShutdown()
{
    // The nodes stay until the clear below.
    for (std::map<unsigned, EffectArch*>::iterator it = g_EffectArchs.begin();
         it != g_EffectArchs.end(); ++it)
    {
        EffectArch* const arch = it->second;
        if (arch == nullptr)
            continue;
        arch->Destruct();
        operator delete(arch);
    }

    g_EffectArchs.clear();

    // Then the FX runtime is unbound.
    VisEffectUnbindFXRuntime();
}

// Retail: 0x0042dd20
VisEffectArch* FindVisEffectByNickname(char const* nickname)
{
    // Every caller passes a StringAlloc result, which is never null (an empty text is a valid key).
    std::map<std::string, VisEffectArch, ALENameLess>::iterator found =
        g_VisEffects.find(std::string(nickname));
    if (found == g_VisEffects.end())
        return nullptr;
    return &found->second;
}

// Default TrailAppearance / BeamEffectArch (all 1.0f).
// Retail: 0x0042e430
void BeamEffectArch::InitDefaults()
{
    Nickname = nullptr;
    SegmentMode = SEGMENT_SPEAR;
    UVModeV = 0;
    UVModeU = 0;
    // Every float from ColorCoreR to the end (the original stores a 28th float, which the port
    // leaves out).
    float* f = &ColorCoreR;
    int index = 0;
    for (index = 0; index < 27; ++index)
        f[index] = 1.0f;
}

// Clamp lengths vs core_width and brightness to [0.01, 1].
// Retail: 0x0042e920
void BeamEffectArch::Clamp()
{
    if (Radius0 < RadiusNear)
        Radius0 = RadiusNear;
    if (SegmentMode == SEGMENT_SPEAR)
    {
        if (Radius1 < RadiusNear)
            Radius1 = RadiusNear;
    }
    else if (SegmentMode == SEGMENT_BOLT)
    {
        if (Radius1 < SecCoreWidth)
            Radius1 = SecCoreWidth;
    }
    if (RadiusTip < RadiusNear)
        RadiusTip = RadiusNear;

    if (IntensityScale0 < BRIGHT_MIN)
    {
        unsigned bits = BRIGHT_MIN_BITS;
        IntensityScale0 = *reinterpret_cast<float*>(&bits);
    }
    else if (IntensityScale0 > 1.0f)
    {
        unsigned bits = ONE_BITS;
        IntensityScale0 = *reinterpret_cast<float*>(&bits);
    }

    if (IntensityScale1 < BRIGHT_MIN)
    {
        unsigned bits = BRIGHT_MIN_BITS;
        IntensityScale1 = *reinterpret_cast<float*>(&bits);
        return;
    }
    if (IntensityScale1 > 1.0f)
    {
        unsigned bits = ONE_BITS;
        IntensityScale1 = *reinterpret_cast<float*>(&bits);
    }
}

// One INI value into an open BeamSpear/Bolt arch.
// Retail: 0x0042e4a0
bool BeamEffectArch::ParseValue(INIReader* reader)
{
    if (reader->IsValue("tip_color"))
    {
        WriteRGB255(&ColorCoreR, reader->GetValueFloat(0), reader->GetValueFloat(1),
                    reader->GetValueFloat(2));
        return true;
    }
    if (reader->IsValue("tail_color"))
    {
        WriteRGB255(&ColorMidR, reader->GetValueFloat(0), reader->GetValueFloat(1),
                    reader->GetValueFloat(2));
        return true;
    }
    if (reader->IsValue("core_color"))
    {
        WriteRGB255(&ColorOuterR, reader->GetValueFloat(0), reader->GetValueFloat(1),
                    reader->GetValueFloat(2));
        return true;
    }
    if (reader->IsValue("sec_core_color"))
    {
        WriteRGB255(&ColorBand1R, reader->GetValueFloat(0), reader->GetValueFloat(1),
                    reader->GetValueFloat(2));
        return true;
    }
    if (reader->IsValue("outter_color"))
    {
        WriteRGB255(&ColorTipR, reader->GetValueFloat(0), reader->GetValueFloat(1),
                    reader->GetValueFloat(2));
        return true;
    }
    if (reader->IsValue("sec_outter_color"))
    {
        WriteRGB255(&ColorBand2R, reader->GetValueFloat(0), reader->GetValueFloat(1),
                    reader->GetValueFloat(2));
        return true;
    }
    if (reader->IsValue("tip_length"))
    {
        Radius0 = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("tail_length"))
    {
        Radius1 = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("core_length"))
    {
        RadiusMid = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("core_width"))
    {
        RadiusNear = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("sec_core_width"))
    {
        SecCoreWidth = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("head_brightness"))
    {
        IntensityScale0 = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("trail_brightness"))
    {
        IntensityScale1 = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("flash_size"))
    {
        RadiusNearAlt = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("head_width"))
    {
        RadiusTip = reader->GetValueFloat(0);
        return true;
    }
    if (reader->IsValue("head_texture"))
    {
        // ball → 1, star/other → 0 (5-char compare).
        char const* value = reader->GetValueString();
        if (!Match5(value, "star") && Match5(value, "ball"))
            UVModeV = 1;
        else
            UVModeV = 0;
        return true;
    }
    if (!reader->IsValue("trail_texture"))
        return false;

    // thin → 1, wide/other → 0.
    char const* value = reader->GetValueString();
    if (!Match5(value, "wide") && Match5(value, "thin"))
        UVModeU = 1;
    else
        UVModeU = 0;
    return true;
}

// Retail: 0x0042e9e0
BeamEffectArch* FindBeamEffectArchByNickname(char const* nickname)
{
    // The one caller (vis_beam) passes a StringAlloc result.
    std::map<std::string, BeamEffectArch, ALENameLess>::iterator found =
        g_BeamArches.find(std::string(nickname));
    if (found == g_BeamArches.end())
        return nullptr;
    return &found->second;
}

// Retail: 0x0040f080
EffectArch* FindEffectArch(unsigned const* nicknameID)
{
    // lower_bound, unsigned key compare.
    std::map<unsigned, EffectArch*>::iterator const found = g_EffectArchs.lower_bound(*nicknameID);
    if (found == g_EffectArchs.end() || *nicknameID < found->first)
        return nullptr;
    return found->second;
}

// Retail: 0x0040e960
void EffectArch::AddRef(unsigned unusedArg)
{
    // The VisEffect AddRef's result is not read.
    (void)unusedArg;
    if (VisEffect != nullptr)
        VisEffect->AddRef();
    if (SndEffect != nullptr)
        AcquireClientSoundArch(SndEffect);
    RefCount = RefCount + 1;
}

// Retail: 0x0040e990
void EffectArch::Release()
{
    if (VisEffect != nullptr)
        VisEffect->Release();
    if (SndEffect != nullptr)
        ReleaseClientSoundArch(SndEffect);
    RefCount = RefCount - 1;
}

// Resolve one material-cache entry per texture name, in order.
// A name that does not resolve is reported and erased from the name list (the iterator
// stays put); a resolved one is appended to TextureSlots. Returns the last iteration's
// outcome, false for an empty list.
// Retail: 0x0042e1d0
bool VisEffectArch::LoadTextures()
{
    bool ok = false;
    size_t index = 0;
    while (index != Textures.size())
    {
        Archetype::CliMaterialEntry* const slot =
            Archetype::ResolveMaterialEntry(Textures[index].c_str(), true, 0xffffffff);
        ok = slot != nullptr;
        if (ok)
        {
            TextureSlots.push_back(slot);
            ++index;
        }
        else
        {
            // The "%s" before the name is the literal "temp".
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: [VisEffect] %s: Failed to load texture library: %s.  "
                  "Removing from txm list.",
                  "E:\\FL\\Scratch\\Source\\Client\\cmn\\VisEffectArch.cpp", 0x166, "temp",
                  Textures[index].c_str());
            Textures.erase(Textures.begin() + (ptrdiff_t)index);
        }
    }
    return ok;
}

// Archetype::ReleaseMaterialEntrySlot on every slot (inlined in AddRef and Release in the
// original).
void VisEffectArch::ReleaseTextures()
{
    for (size_t index = 0; index < TextureSlots.size(); ++index)
        Archetype::ReleaseMaterialEntrySlot(&TextureSlots[index]);
    TextureSlots.clear();
}

// Retail: 0x0042edb0
VisEffectArch::~VisEffectArch()
{
    // Only a VisEffect still referenced gives anything back.
    if (RefCount > 0)
    {
        ReleaseTextures();
        ALELibRelease(ALEHandle);
        ALEHandle = -1;
    }
}

// Retail: 0x0042e080
bool VisEffectArch::AddRef()
{
    // A live reference only counts up (and answers false).
    bool loaded = false;
    if (RefCount > 0)
    {
        RefCount += 1;
        return loaded;
    }

    if (TextureSlots.size() != Textures.size())
    {
        ReleaseTextures();
        // Its answer is not read.
        LoadTextures();
    }

    // An empty ale name is an error; the count still goes up.
    if (AlchemyPath[0] == '\0')
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\VisEffectArch.cpp", 0x13a,
              "[VisEffect]: Missing ale file name!");
        RefCount += 1;
        return loaded;
    }

    ALEHandle = ALELibLoad(AlchemyPath);
    if (ALEHandle != -1)
        loaded = true;
    RefCount += 1;
    return loaded;
}

// Retail: 0x0042e160
bool VisEffectArch::Release()
{
    RefCount -= 1;
    if (RefCount != 0)
        return false;

    ReleaseTextures();
    ALELibRelease(ALEHandle);
    ALEHandle = -1;
    return true;
}

// Retail: 0x00401160
int ALELibLoad(char const* aleName)
{
    if (aleName[0] == '\0')
        return -1;

    int handle = -1;
    std::map<std::string, ALELibEntry, ALENameLess>::iterator found =
        g_ALELib.find(std::string(aleName));
    if (found != g_ALELib.end())
    {
        found->second.RefCount += 1;
        handle = found->second.Handle;
    }
    if (handle != -1)
        return handle;

    if (DALib::g_Alchemy == nullptr)
        return handle;

    // The DALib::OpenData-shaped FileSystem desc.
    FileSystemDesc desc;
    desc.Init(aleName, "FileSystem");

    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)
            ->CreateInstance(&desc, reinterpret_cast<void**>(&fsOut)) == 0)
    {
        IFileSystem* const filesys = fsOut;
        // Neither result is read.
        DALib::g_Alchemy->LoadNodeLibrary(filesys);
        DALib::g_FxEffectLibrary->LoadALE(filesys);

        handle = g_ALELibNextHandle;
        g_ALELibNextHandle += 1;
        ALELibEntry entry;
        entry.RefCount = 1;
        entry.Handle = handle;
        g_ALELib.insert(std::make_pair(std::string(aleName), entry));
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to load %s.",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\ALELib.cpp", 0x5c, aleName);
    }

    if (fsOut != nullptr)
        fsOut->Release();
    return handle;
}

// Retail: 0x00401300
int ALELibRelease(int handle)
{
    if (handle == -1)
        return -1;

    // Linear walk for the entry holding Handle.
    std::map<std::string, ALELibEntry, ALENameLess>::iterator it = g_ALELib.begin();
    while (it != g_ALELib.end())
    {
        if (it->second.Handle == handle)
            break;
        ++it;
    }
    if (it == g_ALELib.end())
        return -1;

    // Nothing is unloaded.
    it->second.RefCount -= 1;
    int const count = it->second.RefCount;
    if (count != 0 && count < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s ref count < 0!",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\ALELib.cpp", 0x7d, it->first.c_str());
    }
    return count;
}

// Retail: 0x00401380
int ALELibShutdown()
{
    int dangling = 0;
    std::map<std::string, ALELibEntry, ALENameLess>::iterator it = g_ALELib.begin();
    for (; it != g_ALELib.end(); ++it)
    {
        if (it->second.RefCount <= 0)
            continue;

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: ALELib::Shutdown(): %s has %d dangling refs.",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\ALELib.cpp", 0x96, it->first.c_str(),
              it->second.RefCount);
        ++dangling;
    }

    // The handle counter g_ALELibNextHandle is left alone.
    g_ALELib.clear();
    return dangling;
}
