// Loader and registries of the effect archetypes: the m_VisEffect, beam and Effect sections of
// the effects ini files, with lookup by nickname and by effect type.
//
// The structures are declared in vis_effect_arch.h.
//
// Retail: freelancer.exe, Client\cmn\VisEffectArch.cpp and Client\cmn\EffectArch.cpp.

#include "Common/Graphics/vis_effect_arch.h"

#include "alchemy.h"
#include "Common/client_cliobj.h" // Archetype::ResolveMaterialEntry (FUN_0041aa50) / ReleaseMaterialEntrySlot (FUN_0041b030)
#include "common_id.h"
#include "common_ini.h"
#include "dacom.h"
#include "DALib.h"
#include "Space/Effects/effect_type_info.h"
#include "Common/Audio/sound_arch.h"
#include "readfile.h"
#include "text_or_empty.h"

#include <map>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// Defined below; used by BeamArchFindOrInsert / LoadEffectSection.
BeamEffectArch* FindBeamEffectArchByNickname(char const* nickname);
VisEffectArch* FindVisEffectByNickname(char const* nickname);
EffectArch* FindEffectArch(unsigned const* nicknameID);

namespace
{
    static const float COLOR_SCALE = 0.003921569f; // 1/255
    static const float BRIGHT_MIN = 0.01f;
    static const unsigned BRIGHT_MIN_BITS = 0x3c23d70a; // 0.01f
    static const unsigned ONE_BITS = 0x3f800000;       // 1.0f

    // DAT_006164b0 -- the EffectArch registry, a std::map keyed by the nickname's CreateID
    // (unsigned compare, FUN_0052c7a0 / FUN_0046d6d0) holding operator-new'd EffectArchs.
    // Built by the static initializer LAB_0040e9c0, destroyed through atexit LAB_0040e9f0.
    std::map<unsigned, EffectArch*> g_EffectArchs;

    // DAT_00667e14 -- set by FUN_0042e290 once the g_FXRuntime is bound, cleared by FUN_0042e2f0.
    bool g_FXRuntimeBound = false;

    // s_E:\FL\Scratch\Source\Client\cmn\EffectArch.cpp_005c84cc.
    char const g_EffectArchCpp[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\EffectArch.cpp";

    // The nickname id as retail's ID_String::get_string formats it.
    char const* EffectArchNickname(EffectArch const* arch)
    {
        IDString name;
        name.m_ID = arch->m_NicknameID;
        return name.GetString();
    }

    // Client\cmn\ALELib.cpp. The map DAT_00616440 is ordered by stricmp (FUN_004016f0 /
    // FUN_00401130); its value is { use count (node + 0x10), handle (node + 0x14) }.
    struct ALENameLess
    {
        bool operator()(std::string const& a, std::string const& b) const
        {
            return _stricmp(a.c_str(), b.c_str()) < 0;
        }
    };

    struct ALELibEntry
    {
        int refCount;
        int handle;
    };

    std::map<std::string, ALELibEntry, ALENameLess> g_ALELib; // DAT_00616440
    int g_ALELibNextHandle = 1;                                 // DAT_006101d0 (.data init 1)

    // DAT_00667df0 -- Client\cmn\VisEffectArch.cpp's m_VisEffect map, built by the static
    // initializer LAB_0042d8f0 and torn down through atexit LAB_0042d920. Node: key at +0x0c,
    // the m_VisEffect by value at +0x10. Retail keys it by the StringAlloc'd nickname POINTER
    // (unsigned compare FUN_0042f0f0, lower bound FUN_0052c7a0, find FUN_0042dd20).
    // StringAlloc(Text, false) interns through Common's stricmp-ordered StringCache (Common
    // FUN_06333ea0), so two keys are one entry exactly when their texts are stricmp-equal.
    // The port keys the map by the text under the same stricmp (StringAlloc interns, so the
    // entries and lookups are retail's). Only the iteration order differs, and only the exit
    // teardown walks it.
    // Teardown order as in retail's XC table: g_ALELib (slot 0x0060f010, above in this file)
    // and the material cache (client_cliobj.cpp, slot 0x0060f0bc, linked before this file --
    // see the note in freelancer.vcxproj) are built first, so both outlive this map, whose
    // ~VisEffectArch (FUN_0042edb0) releases through them.
    std::map<std::string, VisEffectArch, ALENameLess> g_VisEffects;

    // DAT_00667d78 -- the BeamSpear / BeamBolt map, the same shape: built by the static
    // initializer at 0x0042e320, torn down through atexit 0x0042e350, keyed by the StringAlloc'd
    // nickname pointer (operator[] FUN_0042ed30, find FUN_0042e9e0 through FUN_0052c7a0's
    // lower bound), the value (FUN_0042e430 defaults) at node + 0x10. Keyed here by the text
    // under stricmp for the reason given on g_VisEffects.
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

    // FUN_0042e1d0 (thiscall) -- resolve one material-cache entry per texture name, in order.
    // A name that does not resolve is reported and erased from the name list (the iterator
    // stays put); a resolved one is appended to m_TextureSlots. Returns the last iteration's
    // outcome, false for an empty list.
    bool VisEffectArchLoadTextures(VisEffectArch* vis)
    {
        bool ok = false;
        size_t index = 0;
        while (index != vis->m_Textures.size())
        {
            // FUN_0041aa50.
            Archetype::CliMaterialEntry* const slot =
                Archetype::ResolveMaterialEntry(vis->m_Textures[index].c_str(), true, 0xffffffff);
            ok = slot != nullptr;
            if (ok)
            {
                vis->m_TextureSlots.push_back(slot);
                ++index;
            }
            else
            {
                // The "%s" before the name is the .rdata literal "temp".
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: [VisEffect] %s: Failed to load texture library: %s.  "
                      "Removing from txm list.",
                      "E:\\FL\\Scratch\\Source\\Client\\cmn\\VisEffectArch.cpp", 0x166, "temp",
                      vis->m_Textures[index].c_str());
                vis->m_Textures.erase(vis->m_Textures.begin() + (ptrdiff_t)index);
            }
        }
        return ok;
    }

    // Inlined in FUN_0042e080 and FUN_0042e160: FUN_0041b030 on every slot.
    void VisEffectArchReleaseTextures(VisEffectArch* vis)
    {
        for (size_t index = 0; index < vis->m_TextureSlots.size(); ++index)
            Archetype::ReleaseMaterialEntrySlot(&vis->m_TextureSlots[index]);
        vis->m_TextureSlots.clear();
    }

    // FUN_0042e430 — default TrailAppearance / BeamEffectArch (all 1.0f).
    void BeamArchInitDefaults(BeamEffectArch* arch)
    {
        memset(arch, 0, sizeof(*arch));
        arch->nickname = nullptr;
        arch->segmentMode = 0;
        arch->uvModeV = 0;
        arch->uvModeU = 0;
        float* f = &arch->colorCoreR;
        int index = 0;
        for (index = 0; index < 28; ++index)
            f[index] = 1.0f;
    }

    // FUN_0042e920 — clamp lengths vs core_width and brightness to [0.01, 1].
    void BeamArchClamp(BeamEffectArch* arch)
    {
        if (arch->radius0 < arch->radiusNear)
            arch->radius0 = arch->radiusNear;
        if (arch->segmentMode == 0)
        {
            if (arch->radius1 < arch->radiusNear)
                arch->radius1 = arch->radiusNear;
        }
        else if (arch->segmentMode == 1)
        {
            if (arch->radius1 < arch->secCoreWidth)
                arch->radius1 = arch->secCoreWidth;
        }
        if (arch->radiusTip < arch->radiusNear)
            arch->radiusTip = arch->radiusNear;

        if (arch->intensityScale0 < BRIGHT_MIN)
        {
            unsigned bits = BRIGHT_MIN_BITS;
            arch->intensityScale0 = *reinterpret_cast<float*>(&bits);
        }
        else if (arch->intensityScale0 > 1.0f)
        {
            unsigned bits = ONE_BITS;
            arch->intensityScale0 = *reinterpret_cast<float*>(&bits);
        }

        if (arch->intensityScale1 < BRIGHT_MIN)
        {
            unsigned bits = BRIGHT_MIN_BITS;
            arch->intensityScale1 = *reinterpret_cast<float*>(&bits);
            return;
        }
        if (arch->intensityScale1 > 1.0f)
        {
            unsigned bits = ONE_BITS;
            arch->intensityScale1 = *reinterpret_cast<float*>(&bits);
        }
    }

    void WriteRGB255(float* dest, float r, float g, float b)
    {
        dest[0] = r * COLOR_SCALE;
        dest[1] = g * COLOR_SCALE;
        dest[2] = b * COLOR_SCALE;
    }

    // FUN_0042e4a0 — one INI value into an open BeamSpear/Bolt arch.
    bool BeamArchParseValue(BeamEffectArch* arch, INIReader* reader)
    {
        if (reader->IsValue("tip_color"))
        {
            WriteRGB255(&arch->colorCoreR, reader->GetValueFloat(0), reader->GetValueFloat(1),
                        reader->GetValueFloat(2));
            return true;
        }
        if (reader->IsValue("tail_color"))
        {
            WriteRGB255(&arch->colorMidR, reader->GetValueFloat(0), reader->GetValueFloat(1),
                        reader->GetValueFloat(2));
            return true;
        }
        if (reader->IsValue("core_color"))
        {
            WriteRGB255(&arch->colorOuterR, reader->GetValueFloat(0), reader->GetValueFloat(1),
                        reader->GetValueFloat(2));
            return true;
        }
        if (reader->IsValue("sec_core_color"))
        {
            WriteRGB255(&arch->colorBand1R, reader->GetValueFloat(0), reader->GetValueFloat(1),
                        reader->GetValueFloat(2));
            return true;
        }
        if (reader->IsValue("outter_color"))
        {
            WriteRGB255(&arch->colorTipR, reader->GetValueFloat(0), reader->GetValueFloat(1),
                        reader->GetValueFloat(2));
            return true;
        }
        if (reader->IsValue("sec_outter_color"))
        {
            WriteRGB255(&arch->colorBand2R, reader->GetValueFloat(0), reader->GetValueFloat(1),
                        reader->GetValueFloat(2));
            return true;
        }
        if (reader->IsValue("tip_length"))
        {
            arch->radius0 = reader->GetValueFloat(0);
            return true;
        }
        if (reader->IsValue("tail_length"))
        {
            arch->radius1 = reader->GetValueFloat(0);
            return true;
        }
        if (reader->IsValue("core_length"))
        {
            arch->radiusMid = reader->GetValueFloat(0);
            return true;
        }
        if (reader->IsValue("core_width"))
        {
            arch->radiusNear = reader->GetValueFloat(0);
            return true;
        }
        if (reader->IsValue("sec_core_width"))
        {
            arch->secCoreWidth = reader->GetValueFloat(0);
            return true;
        }
        if (reader->IsValue("head_brightness"))
        {
            arch->intensityScale0 = reader->GetValueFloat(0);
            return true;
        }
        if (reader->IsValue("trail_brightness"))
        {
            arch->intensityScale1 = reader->GetValueFloat(0);
            return true;
        }
        if (reader->IsValue("flash_size"))
        {
            arch->radiusNearAlt = reader->GetValueFloat(0);
            return true;
        }
        if (reader->IsValue("head_width"))
        {
            arch->radiusTip = reader->GetValueFloat(0);
            return true;
        }
        if (reader->IsValue("head_texture"))
        {
            // ball → 1, star/other → 0 (5-char compare).
            char const* value = reader->GetValueString();
            if (!Match5(value, "star") && Match5(value, "ball"))
                arch->uvModeV = 1;
            else
                arch->uvModeV = 0;
            return true;
        }
        if (!reader->IsValue("trail_texture"))
            return false;

        // thin → 1, wide/other → 0.
        char const* value = reader->GetValueString();
        if (!Match5(value, "wide") && Match5(value, "thin"))
            arch->uvModeU = 1;
        else
            arch->uvModeU = 0;
        return true;
    }

    BeamEffectArch* BeamArchFindOrInsert(char const* nickname)
    {
        // FUN_0042ed30 (thiscall on DAT_00667d78, RET 4): the map's operator[] with FUN_0042e430
        // defaults. An existing entry is returned untouched.
        std::map<std::string, BeamEffectArch, ALENameLess>::iterator found =
            g_BeamArches.find(std::string(nickname));
        if (found != g_BeamArches.end())
            return &found->second;
        BeamEffectArch defaults;
        BeamArchInitDefaults(&defaults);
        std::pair<std::map<std::string, BeamEffectArch, ALENameLess>::iterator, bool> inserted =
            g_BeamArches.insert(
                std::pair<std::string const, BeamEffectArch>(std::string(nickname), defaults));
        return &inserted.first->second;
    }

    // FUN_0042e850 (cdecl) -- one [BeamSpear] / [BeamBolt] section; both headers reach it from
    // one call in FUN_0040eac0. Returns whether an arch was selected.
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
                current->nickname = nick;
                // Any other header leaves +0x04 as it was.
                if (reader->IsHeader("BeamSpear"))
                    current->segmentMode = 0;
                else if (reader->IsHeader("BeamBolt"))
                    current->segmentMode = 1;
            }
            else if (current != nullptr)
            {
                BeamArchParseValue(current, reader);
            }
            haveValue = reader->ReadValue();
        }
        if (current != nullptr)
            BeamArchClamp(current);
        return current != nullptr;
    }

    // FUN_00402180 -- _vsnprintf into a 0x2000-byte buffer; FUN_0040e300 hands the text to
    // INI_Reader::log_link.
    void EffectArchLogLink(INIReader* reader, char const* format, char const* a, char const* b)
    {
        char buffer[0x2000];
        _snprintf(buffer, sizeof(buffer), format, a, b);
        reader->LogLink(buffer);
    }

    // FUN_0040e300 (thiscall on the arch, RET 4) -- one INI value into an open [Effect] arch;
    // true for every key it knows (a failed lookup included), false otherwise.
    bool EffectArchParseValue(EffectArch* effect, INIReader* reader)
    {
        if (reader->IsValue("nickname"))
        {
            effect->m_NicknameID = CreateID(reader->GetValueString());
            return true;
        }
        if (reader->IsValue("effect_type"))
        {
            // FUN_004fd500 into +0x00; 0x2f (unknown): log_link("") and an error.
            int const typeIndex = EffectTypeIndexFromName(reader->GetValueString());
            effect->m_EffectType = typeIndex;
            if (typeIndex == EFFECT_TYPE_COUNT)
            {
                reader->LogLink("");
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_EffectArchCpp, 0x3a,
                      "unknown effect type");
                return true;
            }
            // FUN_004fd560; no info -> an error naming the index.
            EffectTypeInfo const* const info = EffectTypeInfoByIndex(typeIndex);
            if (info == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: EffectTypeInfo missing for EffectType (%d)",
                      g_EffectArchCpp, 0x47, effect->m_EffectType);
                return true;
            }
            // An unordered run_time clears the bit.
            if (info->runTime < 0.0f)
                effect->m_Flags = (unsigned char)(effect->m_Flags | EFFECT_ARCH_FLAG_LOOPING);
            else
                effect->m_Flags = (unsigned char)(effect->m_Flags & ~EFFECT_ARCH_FLAG_LOOPING);
            return true;
        }
        // FUN_0042dd20; a hit also copies the m_VisEffect's nickname into +0x0c.
        if (reader->IsValue("vis_effect"))
        {
            char const* const name = StringAlloc(reader->GetValueString(), false);
            effect->m_VisEffect = FindVisEffectByNickname(name);
            if (effect->m_VisEffect != nullptr)
                effect->m_VisEffectName = effect->m_VisEffect->m_Nickname;
            if (effect->m_VisEffect == nullptr)
            {
                EffectArchLogLink(reader, "[Effect] %s couldn't find [VisEffect] %s.",
                                  EffectArchNickname(effect), name);
            }
            return true;
        }
        // A miss reports the same [m_VisEffect] text (retail jumps back into vis_effect's test).
        if (reader->IsValue("vis_generic"))
        {
            char const* const name = StringAlloc(reader->GetValueString(), false);
            effect->m_VisGeneric = FindVisEffectByNickname(name);
            if (effect->m_VisGeneric == nullptr)
            {
                EffectArchLogLink(reader, "[Effect] %s couldn't find [VisEffect] %s.",
                                  EffectArchNickname(effect), name);
            }
            return true;
        }
        // FUN_0042e9e0.
        if (reader->IsValue("vis_beam"))
        {
            char const* const name = StringAlloc(reader->GetValueString(), false);
            effect->m_VisBeam = FindBeamEffectArchByNickname(name);
            if (effect->m_VisBeam == nullptr)
            {
                EffectArchLogLink(reader, "[Effect] %s couldn't find [VisBeam] %s.",
                                  EffectArchNickname(effect), name);
            }
            return true;
        }
        // FUN_0042ae40.
        if (reader->IsValue("snd_effect"))
        {
            char const* const name = reader->GetValueString();
            IDString soundID;
            soundID.m_ID = CreateID(name);
            effect->m_SndEffect = LookupClientSoundArch(&soundID);
            if (effect->m_SndEffect == nullptr)
            {
                char const* const soundText = soundID.GetString();
                EffectArchLogLink(reader, "[Effect] %s couldn't find [Sound] %s.",
                                  EffectArchNickname(effect), soundText);
            }
            return true;
        }
        // At most 0x1f characters.
        if (reader->IsValue("lgt_effect"))
        {
            char const* const name = reader->GetValueString();
            if (name == nullptr)
            {
                effect->m_LgtEffectLen = 0;
                effect->m_LgtEffect[0] = '\0';
                return true;
            }
            size_t len = strlen(name);
            if (len >= 0x20)
                len = 0x1f;
            memcpy(effect->m_LgtEffect, name, len);
            effect->m_LgtEffect[len] = '\0';
            effect->m_LgtEffectLen = (unsigned)len;
            return true;
        }
        if (reader->IsValue("lgt_range_scale"))
        {
            effect->m_LgtRangeScale = reader->GetValueFloat(0);
            return true;
        }
        if (reader->IsValue("lgt_time_scale"))
        {
            effect->m_LgtTimeScale = reader->GetValueFloat(0);
            return true;
        }
        if (reader->IsValue("lgt_radius"))
        {
            effect->m_LgtRadius = reader->GetValueFloat(0);
            return true;
        }
        if (!reader->IsValue("lgt_color"))
            return false;

        // Three ftol'd floats; only the low bytes are kept.
        effect->m_LgtColorR = (unsigned char)(long)reader->GetValueFloat(0);
        effect->m_LgtColorG = (unsigned char)(long)reader->GetValueFloat(1);
        effect->m_LgtColorB = (unsigned char)(long)reader->GetValueFloat(2);
        return true;
    }

    // The four bytes +0x4c..+0x4f as the one dword FUN_0040e6e0 compares and prints.
    unsigned EffectArchColorDword(EffectArch const* arch)
    {
        return ((unsigned)arch->m_LgtColorA << 24) |
               ((unsigned)arch->m_LgtColorB << 16) |
               ((unsigned)arch->m_LgtColorG << 8) |
               (unsigned)arch->m_LgtColorR;
    }

    // The dword +0x50..+0x53 FUN_0040e6e0 compares and copies.
    unsigned EffectArchFlagsDword(EffectArch const* arch)
    {
        return (unsigned)arch->m_Flags |
               ((unsigned)arch->m_FlagsHigh[0] << 8) |
               ((unsigned)arch->m_FlagsHigh[1] << 16) |
               ((unsigned)arch->m_FlagsHigh[2] << 24);
    }

    // FUN_0040e6e0 (thiscall on the registered arch, RET 4) -- a reload's copy of an [Effect]
    // merged into the registered one: every field that differs is warned about, then copied.
    void EffectArchMerge(EffectArch* existing, EffectArch const* incoming)
    {
        // The new m_VisEffect is named by its ale name, "NULL" without one.
        if (incoming->m_VisEffect != existing->m_VisEffect)
        {
            char const* const newName =
                incoming->m_VisEffect != nullptr ? incoming->m_VisEffect->m_AlchemyPath : "NULL";
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s: 'vis_effect' changed to %s",
                  g_EffectArchCpp, 0x89, EffectArchNickname(existing), newName);
            existing->m_VisEffect = incoming->m_VisEffect;
            existing->m_VisEffectName = incoming->m_VisEffectName;
        }

        // The pointer is copied; nothing is acquired.
        if (incoming->m_SndEffect != existing->m_SndEffect)
        {
            char const* const newName =
                incoming->m_SndEffect != nullptr
                    ? incoming->m_SndEffect->GetFileName()
                    : "NULL";
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s: 'snd_effect' changed to %s",
                  g_EffectArchCpp, 0x93, EffectArchNickname(existing), newName);
            existing->m_SndEffect = incoming->m_SndEffect;
        }

        // Retail prints the old light name where the other messages print the arch nickname.
        if (strcmp(existing->m_LgtEffect, incoming->m_LgtEffect) != 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s: 'lgt_effect.name' changed to %s.",
                  g_EffectArchCpp, 0x97, existing->m_LgtEffect, incoming->m_LgtEffect);
            size_t len = strlen(incoming->m_LgtEffect);
            if (len >= 0x20)
                len = 0x1f;
            memmove(existing->m_LgtEffect, incoming->m_LgtEffect, len);
            existing->m_LgtEffect[len] = '\0';
            existing->m_LgtEffectLen = (unsigned)len;
        }

        // An unordered pair counts as changed.
        if (incoming->m_LgtRangeScale != existing->m_LgtRangeScale)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: %.2f: 'lgt_effect.range_scale' changed to %.2f.",
                  g_EffectArchCpp, 0x98, (double)existing->m_LgtRangeScale,
                  (double)incoming->m_LgtRangeScale);
            existing->m_LgtRangeScale = incoming->m_LgtRangeScale;
        }
        if (incoming->m_LgtTimeScale != existing->m_LgtTimeScale)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: %.2f: 'lgt_effect.time_scale' changed to %.2f.",
                  g_EffectArchCpp, 0x99, (double)existing->m_LgtTimeScale,
                  (double)incoming->m_LgtTimeScale);
            existing->m_LgtTimeScale = incoming->m_LgtTimeScale;
        }

        unsigned const oldColor = EffectArchColorDword(existing);
        unsigned const newColor = EffectArchColorDword(incoming);
        if (newColor != oldColor)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %x: 'lgt_color_value' changed to %x.",
                  g_EffectArchCpp, 0x9b, oldColor, newColor);
            existing->m_LgtColorR = incoming->m_LgtColorR;
            existing->m_LgtColorG = incoming->m_LgtColorG;
            existing->m_LgtColorB = incoming->m_LgtColorB;
            existing->m_LgtColorA = incoming->m_LgtColorA;
        }

        if (incoming->m_LgtRadius != existing->m_LgtRadius)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %2.f: 'lgt_radius' changed to %2.f.",
                  g_EffectArchCpp, 0x9c, (double)existing->m_LgtRadius,
                  (double)incoming->m_LgtRadius);
            existing->m_LgtRadius = incoming->m_LgtRadius;
        }

        unsigned const oldFlags = EffectArchFlagsDword(existing);
        unsigned const newFlags = EffectArchFlagsDword(incoming);
        if (newFlags == oldFlags)
            return;

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %x: 'flags' changed to %x.", g_EffectArchCpp,
              0x9e, oldFlags, newFlags);
        existing->m_Flags = incoming->m_Flags;
        existing->m_FlagsHigh[0] = incoming->m_FlagsHigh[0];
        existing->m_FlagsHigh[1] = incoming->m_FlagsHigh[1];
        existing->m_FlagsHigh[2] = incoming->m_FlagsHigh[2];
    }

    // FUN_0040eac0's [Effect] branch.
    void LoadEffectSection(INIReader* reader, bool reload)
    {
        // FUN_0040e250 inlined (a failed new leaves a null arch, which the value loop then
        // writes through, as retail).
        EffectArch* const arch = static_cast<EffectArch*>(operator new(sizeof(EffectArch)));
        if (arch != nullptr)
            arch->Construct();

        while (reader->ReadValue())
            EffectArchParseValue(arch, reader);

        // FUN_0046d6d0.
        std::pair<std::map<unsigned, EffectArch*>::iterator, bool> const inserted =
            g_EffectArchs.insert(std::make_pair(arch->m_NicknameID, arch));
        if (inserted.second)
            return;

        if (reload)
        {
            EffectArchMerge(inserted.first->second, arch);
        }
        else
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: [Effect] nickname = %s value is not unique. Aborted "
                  "second version.",
                  g_EffectArchCpp, 0xfc, EffectArchNickname(arch));
        }

        // FUN_0040e2a0 inlined.
        if (arch != nullptr)
        {
            arch->Destruct();
            operator delete(arch);
        }
    }

    // FUN_0042e290 (cdecl) -- once (DAT_00667e14), with an g_FXRuntime: IFxRuntime +0x10 and
    // +0x0c get DALib::g_Alchemy, +0x14 gets DALib::g_FxEffectLibrary.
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

    // FUN_0042e2f0 (cdecl) -- DALib::g_Alchemy vt+0x24 (ClearNodeLibrary) and
    // DALib::g_FxEffectLibrary vt+0x24 (ClearEffects), each when present; the bind latch drops.
    void VisEffectUnbindFXRuntime()
    {
        if (DALib::g_Alchemy != nullptr)
            DALib::g_Alchemy->ClearNodeLibrary();
        if (DALib::g_FxEffectLibrary != nullptr)
            DALib::g_FxEffectLibrary->ClearEffects();
        g_FXRuntimeBound = false;
    }

    // FUN_0042dc40 -- one [m_VisEffect] section: "nickname" selects the entry (find-or-insert,
    // FUN_0042eaa0 on DAT_00667df0); every other key goes to FUN_0042de30 on the selected
    // entry, and keys before the first nickname are dropped. Returns whether an entry was
    // selected; the one caller drops it.
    bool VisEffectLoadSection(INIReader* reader)
    {
        VisEffectArch* entry = nullptr;

        bool haveValue = reader->ReadValue();
        while (haveValue)
        {
            if (reader->IsValue("nickname"))
            {
                // FUN_0042eaa0: find or insert; the nickname is stored either way.
                char const* const nick = StringAlloc(reader->GetValueString(), false);
                entry = &g_VisEffects[std::string(nick)];
                entry->m_Nickname = nick;
            }
            else if (entry != nullptr)
            {
                // FUN_0042de30 (thiscall, RET 4): the first matching key wins.
                if (reader->IsValue("effect_crc"))
                {
                    entry->m_EffectCRC = (unsigned long)reader->GetValueInt(0);
                }
                else if (reader->IsValue("has_alpha"))
                {
                    entry->m_HasAlpha = reader->GetValueBool(0);
                }
                else if (reader->IsValue("alchemy"))
                {
                    // Retail stores a StringAlloc'd pointer; the port copies at most
                    // MAX_PATH-1 characters, and longer paths cannot be opened by either.
                    CopyZ(entry->m_AlchemyPath, MAX_PATH, reader->GetValueString());
                }
                else if (reader->IsValue("textures"))
                {
                    char const* const texture = reader->GetValueString();
                    entry->m_Textures.push_back(std::string(TextOrEmpty(texture)));
                }
            }
            haveValue = reader->ReadValue();
        }
        return entry != nullptr;
    }
}

int EffectArchLoadINI(char const* path, bool reload)
{
    // FUN_0040eac0.
    VisEffectBindFXRuntime();

    // The answer is the growth of DAT_006164c0.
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
                LoadEffectLODSection(&reader);  // FUN_0042dae0
            }
            else if (reader.IsHeader("EffectType"))
            {
                LoadEffectTypeSection(&reader); // FUN_004fd5a0
            }
            else if (reader.IsHeader("VisEffect"))
            {
                VisEffectLoadSection(&reader);  // FUN_0042dc40
            }
            else if (reader.IsHeader("BeamSpear") || reader.IsHeader("BeamBolt"))
            {
                // FUN_0042e850 reads the kind from the header itself.
                LoadBeamSection(&reader);
            }
        } while (reader.ReadHeader());
    }

    return (int)(g_EffectArchs.size() - oldCount);
}

void EffectArch::Construct()
{
    // FUN_0040e250 (also inlined in FUN_0040eac0).
    m_EffectType = 0;          // +0x00
    m_NicknameID = 0;          // +0x04  ID_String()
    m_VisEffect = nullptr;     // +0x08
    m_VisEffectName = nullptr; // +0x0c  CacheString()
    m_VisGeneric = nullptr;    // +0x10
    m_VisBeam = nullptr;       // +0x14
    m_SndEffect = nullptr;     // +0x18
    m_LgtEffectLen = 0;        // +0x1c
    m_LgtEffect[0] = '\0';     // +0x20  (a byte store)
    m_LgtRangeScale = 1.0f;    // +0x40
    m_LgtTimeScale = 1.0f;     // +0x44
    m_LgtRadius = 0.0f;        // +0x48
    m_LgtColorR = 0xff;        // +0x4c  (one dword store of -1)
    m_LgtColorG = 0xff;
    m_LgtColorB = 0xff;
    m_LgtColorA = 0xff;
    m_Flags = 0;               // +0x50  (a dword store)
    m_FlagsHigh[0] = 0;
    m_FlagsHigh[1] = 0;
    m_FlagsHigh[2] = 0;
    m_RefCount = 0;            // +0x54
}

void EffectArch::Destruct()
{
    // FUN_0040e2a0 (also inlined in FUN_0040eac0 and FUN_0040ef30).
    int dangling = m_RefCount;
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

void EffectArchShutdown()
{
    // FUN_0040ef30. The nodes stay until the clear below.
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

    // Tail jump to FUN_0042e2f0.
    VisEffectUnbindFXRuntime();
}

VisEffectArch* FindVisEffectByNickname(char const* nickname)
{
    // FUN_0042dd20 (cdecl; retail takes the StringAlloc'd CacheString by address). Every caller
    // passes a StringAlloc result, which is never null (an empty text is a valid key).
    std::map<std::string, VisEffectArch, ALENameLess>::iterator found =
        g_VisEffects.find(std::string(nickname));
    if (found == g_VisEffects.end())
        return nullptr;
    return &found->second;
}

BeamEffectArch* FindBeamEffectArchByNickname(char const* nickname)
{
    // FUN_0042e9e0 (cdecl, &StringAlloc'd CacheString). The one caller (vis_beam) passes a
    // StringAlloc result.
    std::map<std::string, BeamEffectArch, ALENameLess>::iterator found =
        g_BeamArches.find(std::string(nickname));
    if (found == g_BeamArches.end())
        return nullptr;
    return &found->second;
}

EffectArch* FindEffectArch(unsigned const* nicknameID)
{
    // FUN_0040f080 (cdecl): FUN_0052c7a0 lower_bound, unsigned key compare.
    std::map<unsigned, EffectArch*>::iterator const found = g_EffectArchs.lower_bound(*nicknameID);
    if (found == g_EffectArchs.end() || *nicknameID < found->first)
        return nullptr;
    return found->second;
}

void EffectArch::AddRef(unsigned unusedArg)
{
    // FUN_0040e960. The m_VisEffect AddRef's result is not read.
    (void)unusedArg;
    if (m_VisEffect != nullptr)
        m_VisEffect->AddRef();
    if (m_SndEffect != nullptr)
        AcquireClientSoundArch(m_SndEffect);
    m_RefCount = m_RefCount + 1;
}

void EffectArch::Release()
{
    // FUN_0040e990.
    if (m_VisEffect != nullptr)
        m_VisEffect->Release();
    if (m_SndEffect != nullptr)
        ReleaseClientSoundArch(m_SndEffect);
    m_RefCount = m_RefCount - 1;
}

VisEffectArch::~VisEffectArch()
{
    // FUN_0042edb0: only a m_VisEffect still referenced gives anything back.
    if (m_RefCount > 0)
    {
        VisEffectArchReleaseTextures(this);
        ALELibRelease(m_ALEHandle);
        m_ALEHandle = -1;
    }
}

bool VisEffectArch::AddRef()
{
    // FUN_0042e080. A live reference only counts up (and answers false).
    bool loaded = false;
    if (m_RefCount > 0)
    {
        m_RefCount += 1;
        return loaded;
    }

    if (m_TextureSlots.size() != m_Textures.size())
    {
        VisEffectArchReleaseTextures(this);
        // Its answer is not read.
        VisEffectArchLoadTextures(this);
    }

    // An empty ale name is an error; the count still goes up.
    if (m_AlchemyPath[0] == '\0')
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\VisEffectArch.cpp", 0x13a,
              "[VisEffect]: Missing ale file name!");
        m_RefCount += 1;
        return loaded;
    }

    m_ALEHandle = ALELibLoad(m_AlchemyPath);
    if (m_ALEHandle != -1)
        loaded = true;
    m_RefCount += 1;
    return loaded;
}

bool VisEffectArch::Release()
{
    // FUN_0042e160.
    m_RefCount -= 1;
    if (m_RefCount != 0)
        return false;

    VisEffectArchReleaseTextures(this);
    ALELibRelease(m_ALEHandle);
    m_ALEHandle = -1;
    return true;
}

int ALELibLoad(char const* aleName)
{
    // FUN_00401160 (cdecl; retail takes the CacheString by address and reads its char*).
    if (aleName[0] == '\0')
        return -1;

    int handle = -1;
    std::map<std::string, ALELibEntry, ALENameLess>::iterator found =
        g_ALELib.find(std::string(aleName));
    if (found != g_ALELib.end())
    {
        found->second.refCount += 1;
        handle = found->second.handle;
    }
    if (handle != -1)
        return handle;

    if (DALib::g_Alchemy == nullptr)
        return handle;

    // The DALib::OpenData-shaped FileSystem desc (as FUN_00420dd0 builds it).
    FileSystemAggDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.size = 0x34;
    desc.componentName = "FileSystem";
    desc.dataPath = aleName;
    desc.access = GENERIC_READ;
    desc.shareMode = FILE_SHARE_READ;
    desc.creation = OPEN_EXISTING;
    desc.flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc.findHandle = 0xffffffff;

    IFileSystem* fsOut = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_Data)
            ->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), reinterpret_cast<void**>(&fsOut)) == 0)
    {
        IFileSystem* const filesys = fsOut;
        // Neither result is read.
        DALib::g_Alchemy->LoadNodeLibrary(filesys);
        DALib::g_FxEffectLibrary->LoadALE(filesys);

        handle = g_ALELibNextHandle;
        g_ALELibNextHandle += 1;
        ALELibEntry entry;
        entry.refCount = 1;
        entry.handle = handle;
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

int ALELibRelease(int handle)
{
    // FUN_00401300 (cdecl).
    if (handle == -1)
        return -1;

    // Linear walk for the entry holding Handle.
    std::map<std::string, ALELibEntry, ALENameLess>::iterator it = g_ALELib.begin();
    while (it != g_ALELib.end())
    {
        if (it->second.handle == handle)
            break;
        ++it;
    }
    if (it == g_ALELib.end())
        return -1;

    // Nothing is unloaded.
    it->second.refCount -= 1;
    int const count = it->second.refCount;
    if (count != 0 && count < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s ref count < 0!",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\ALELib.cpp", 0x7d, it->first.c_str());
    }
    return count;
}

int ALELibShutdown()
{
    // FUN_00401380 (cdecl).
    int dangling = 0;
    std::map<std::string, ALELibEntry, ALENameLess>::iterator it = g_ALELib.begin();
    for (; it != g_ALELib.end(); ++it)
    {
        if (it->second.refCount <= 0)
            continue;

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: ALELib::Shutdown(): %s has %d dangling refs.",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\ALELib.cpp", 0x96, it->first.c_str(),
              it->second.refCount);
        ++dangling;
    }

    // The handle counter DAT_006101d0 is left alone.
    g_ALELib.clear();
    return dangling;
}
