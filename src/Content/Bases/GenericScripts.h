// Generic bar scripts (scripts\gcs\genericScripts.ini, [GenericScripts]) and the per-voice GCS
// exclusions (scripts\GCS\GCSExcl.ini, [GCS_Exclusions]).
//
// A generic script is a set of segments a bar character plays; the bar behavior builder that
// turns a character and its offer into a behavior is in GenericScripts.cpp.
//
// Retail: Content.dll, TU34 (06f00670-06f03fa0).

#pragma once

#include "Bases/BaseDB.h"     // BarCharacterList

#include <map>
#include <string>
#include <vector>

struct CharacterBehaviorDescription;   // common_iface.h

// The [GenericScripts] set_segment names: the .data 06fce380 {value, name} table that
// FUN_06f01d70 matches (stricmp); each value is its index. The codes are retail's own.
enum GenericScriptSegmentType
{
    GSEG_FIDGET = 0x00,
    GSEG_A01AG = 0x01,
    GSEG_A02AG = 0x02,
    GSEG_A02CG = 0x03,
    GSEG_A02DG = 0x04,
    GSEG_A02EB = 0x05,
    GSEG_A03AG = 0x06,
    GSEG_A04AG = 0x07,
    GSEG_C01AR = 0x08,
    GSEG_D01AN = 0x09,
    GSEG_D01BG = 0x0a,
    GSEG_D01CG = 0x0b,
    GSEG_D01DG = 0x0c,
    GSEG_D01FG = 0x0d,
    GSEG_D01FGM = 0x0e,
    GSEG_D01HG = 0x0f,
    GSEG_D01KG = 0x10,
    GSEG_D01KGM = 0x11,
    GSEG_D02AP = 0x12,
    GSEG_D02APM = 0x13,
    GSEG_D02BP = 0x14,
    GSEG_D02DP = 0x15,
    GSEG_D02EP = 0x16,
    GSEG_D03AN = 0x17,
    GSEG_D04AG = 0x18,
    GSEG_D04BB = 0x19,
    GSEG_D05AP = 0x1a,
    GSEG_D05BP = 0x1b,
    GSEG_D06AG = 0x1c,
    GSEG_D07AG = 0x1d,
    GSEG_D07BG = 0x1e,
    GSEG_F01AB = 0x1f,
    GSEG_F01BB = 0x20,
    GSEG_F01DG = 0x21,
    GSEG_F01EG = 0x22,
    GSEG_F01FG = 0x23,
    GSEG_F01JG = 0x24,
    GSEG_F02AP = 0x25,
    GSEG_F03AR = 0x26,
    GSEG_F03BR = 0x27,
    GSEG_F03CR = 0x28,
    GSEG_F03DR = 0x29,
    GSEG_F04AG = 0x2a,
    GSEG_F04DG = 0x2b,
    GSEG_F04FG = 0x2c,
    GSEG_F04GP = 0x2d,
    GSEG_F05AG = 0x2e,
    GSEG_F05BG = 0x2f,
    GSEG_F05CG = 0x30,
    GSEG_F06AP = 0x31,
    GSEG_F07AP = 0x32,
    GSEG_F07BP = 0x33,
    GSEG_F07CP = 0x34,
    GSEG_F08DR = 0x35,
    GSEG_F08BR = 0x36,
    GSEG_F08CR = 0x37,
    GSEG_F09BP = 0x38,
    GSEG_F10AR = 0x39,
    GSEG_F10BR = 0x3a,
    GSEG_F10BRM = 0x3b,
    GSEG_W01CG = 0x3c,
    GSEG_W01BB = 0x3d,
    GSEG_W02AF = 0x3e,
    GSEG_W03BB = 0x3f,
    GSEG_W04BP = 0x40,
    GSEG_W04CP = 0x41,
    GSEG_COUNT = 0x42,   // also the loader's "no segment" default
};

// DAT_06fcf478: 0x108 vectors of script names, index Posture + 2 * (Gender + 2 * Segment)
// (0x42 segments x 2 genders x 2 postures). Constructed by LAB_06f01c00 (eh vector ctor,
// element ctor LAB_06f01c50), destroyed by the atexit FUN_06f01c30.
extern std::vector<std::string> g_GenericScripts[0x108];

// DAT_06fd04f8: voice id -> script names that voice must not play. Constructed by
// LAB_06f01af0, destroyed by the atexit FUN_06f01b20.
extern std::map<unsigned int, std::vector<std::string>> g_GcsExclusions;

// FUN_06f01d70: fill g_GenericScripts from the given ini (BaseSupport ctor).
void __cdecl LoadGenericScripts(char const* path);
// FUN_06f01c70: clear every g_GenericScripts vector (BaseSupport dtor).
void __cdecl UnloadGenericScripts();
// FUN_06f02330: fill g_GcsExclusions from the given ini (LoadContentGameTables).
void __cdecl LoadGcsExclusions(char const* path);

// FUN_06f020c0: a random script of the (Segment, Gender, Posture) list that VoiceId is not
// excluded from; null when there is none. Gender 1 selects the "male" lists, Posture 0 the
// "stand" lists.
char const* __cdecl PickGenericScript(int segment, int gender, int posture, unsigned int voiceID);
// FUN_06f020a0: PickGenericScript(GSEG_FIDGET, Gender, Posture, 0).
char const* __cdecl PickFidgetScript(int gender, int posture);

// FUN_06f01ab0 (thiscall on the description, RET 8; callers FUN_06f00b90, inlined seven
// times in the bar scene creator FUN_06ea9640): Text is appended to the second string array
// with Value when it is non-null and non-empty. No bound check (32 slots), as in retail.
void AppendBehaviorText(CharacterBehaviorDescription* behavior, char const* text,
                        unsigned int value);

// FUN_06f00b60 (cdecl): a character on a placement gets the behavior built by FUN_06f00b90.
void __cdecl StartBarCharacterScript(BarCharacterList::iterator character);
