// ScriptBehavior, the serializable description of a scripted character behavior, and its input
// record CharacterBehaviorDescription.
//
// Implemented in Bases/common_scriptbehavior.cpp.
//
// Retail: Common.dll, class ScriptBehavior.

#pragma once

#include "common_exports.h"
#include "common_iface.h"
#include "common_text.h"

#include <cstddef>

// ============================================================================
// ScriptBehavior — serializable behavior description
// ============================================================================

// The values of DialogType (CharacterBehaviorDescription / ScriptBehavior); the client picks the
// cursor `talk_<name>` of the same name (FCharacterObject::UpdateCursor).
enum CharacterDialogType
{
    DIALOG_BLOWOFF = 0,
    DIALOG_BRIBE = 1,
    DIALOG_RUMOR = 2,
    DIALOG_MISSION = 3,
    DIALOG_INFO = 4,
    DIALOG_STORY = 5,
};

// CharacterBehaviorDescription — input to ScriptBehavior::init.
// Layout from init @ 0xCE530. Not exported by retail (no member of it is in the export
// table; ScriptBehavior::init names it `ABUCharacterBehaviorDescription@@`, a struct).
struct CharacterBehaviorDescription
{
    // Content.dll FUN_06eac990 (thiscall; callers the bar scene creator 06ea9724 and the
    // generic-script behavior builder 06f00bdc), after the two inlined FmtStr zeroing ctors
    // (FUN_06eac680). Retail then runs FmtStr::destroy on both and zeroes their 0x18 bytes
    // again -- a no-op on a freshly constructed FmtStr. IdArray / StringArray (and the pad
    // bytes) are not written.
    CharacterBehaviorDescription()
        : locationID(0), applySpatial(1), autoplay(0), genericScript(1), relocateLocationID(0), startRoomLocationID(0), bindSingleCharacter(1),
          idArrayCount(0), stringArray2Count(0), dialogType(0), offerID(0), offerKind(0),
          rtcID(0), filter(0)
    {
        for (int index = 0; index < 32; ++index)
        {
            stringArray2[index] = nullptr;
            stringArray2Dword[index] = 0;
        }
    }
    // Content.dll FUN_06eacae0 (callers 06f011cb and the inlined copy at 06ea9e86-06ea9ecc):
    // FmtStr::destroy on +0x228 then +0x240, then the members' ~FmtStr (+0x240, +0x228).
    ~CharacterBehaviorDescription()
    {
        nameFmtStr.Destroy();
        descFmtStr.Destroy();
    }

    int locationID;               // +0x00 → this+0x04
    unsigned char applySpatial;  // +0x04 → this[8]
    unsigned char autoplay;      // +0x05 → this[9]
    unsigned char genericScript; // +0x06 → this[10]
    unsigned char Pad07;
    unsigned relocateLocationID;  // +0x08 → this+0x0C
    unsigned startRoomLocationID; // +0x0C → this+0x10
    unsigned char bindSingleCharacter; // +0x10 → this[0x14]
    unsigned char Pad11[3];
    unsigned idArray[32];         // +0x14 .. +0x93
    char const* stringArray[32];  // +0x94 .. +0x113
    int idArrayCount;             // +0x114
    char const* stringArray2[32]; // +0x118 .. +0x197
    unsigned stringArray2Dword[32]; // +0x198 .. +0x217
    int stringArray2Count;        // +0x218
    unsigned dialogType;          // +0x21C
    unsigned offerID;             // +0x220 echoed by the client in IServer::MissionResponse
    unsigned offerKind;           // +0x224 pub::Controller::MissionOfferKind
    FmtStr nameFmtStr;            // +0x228
    FmtStr descFmtStr;            // +0x240
    unsigned rtcID;               // +0x258  retail trailing dword, copied into ScriptBehavior::Field25c
    // +0x25C. pub::GF::CharacterBehaviorCreate reads it
    // (Server.dll .text:06d18043 `MOV EAX,[ESI+0x25c]`) and passes it on as the
    // behaviour record's session filter (FUN_06d122f0 .text:06d12452). init()
    // does not read it.
    unsigned filter;

    // Content.dll FUN_06f01ab0 (RET 8; callers FUN_06f00b90, inlined seven times in the bar
    // scene creator FUN_06ea9640; Content's GenericScripts.cpp): text is appended to the
    // second string array with value when it is non-null and non-empty. No bound check
    // (32 slots), as in retail.
    void AppendText(char const* text, unsigned int value);
};

// ScriptBehavior -- size 0x260: Server.dll's BehaviorRecord is operator new(0x26c) with the
// ScriptBehavior at +0x0c (.text:06d123f1-06d12424), and freelancer.exe's room bucket allocates
// operator new(0x260) for one (.text:0043c8d9). Two FmtStr (0x18 each) at +0x22c and +0x244,
// trailing dword at +0x25c. The default ctor zero-constructs both FmtStr inline
// (.text:0632dccf-0632dd8d) and then calls clear().
class COMMON_API ScriptBehavior
{
public:
    ScriptBehavior();
    ScriptBehavior(ScriptBehavior const& other);
    ~ScriptBehavior();
    ScriptBehavior& operator=(ScriptBehavior const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    // ?get_key@ScriptBehavior@@QBEKXZ -- returns `unsigned long` (K), not `unsigned int`.
    unsigned long GetKey() const;  // retail: get_key
    void Init(CharacterBehaviorDescription const& desc);  // retail: init
    void Marshal(MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(MarshalBuffer* buf);  // retail: unmarshal

public:
    int m_BehaviorID;               // +0x00  default -1
    unsigned m_LocationID;          // +0x04
    unsigned char m_ApplySpatial;  // +0x08  default 1
    unsigned char m_Autoplay;      // +0x09
    unsigned char m_GenericScript; // +0x0A  default 1
    unsigned char Pad0b;
    unsigned m_RelocateLocationID;  // +0x0C
    unsigned m_StartRoomLocationID; // +0x10
    unsigned char m_BindSingleCharacter; // +0x14  default 1
    unsigned char Pad15[3];
    // Two parallel arrays of 0x20 entries each:
    //   ids at +0x18..+0x94 (32 * 4 = 0x80)
    //   strings at +0x98..+0x114 (32 * 4 = 0x80)
    unsigned m_IDArray[32];         // +0x18
    char* m_StringArray[32];        // +0x98
    int m_IDArrayCount;             // +0x118
    // Second pair of arrays -- corrected against ScriptBehavior::init/marshal/unmarshal/operator=
    // decompilation (@ 0xCE530/0xCDF90/0xCE160/0xCE370). The previous "Opaque11c[0xa0]" guess
    // was oversized and mis-sited StringArray2; retail actually keeps:
    //   strings at +0x11C..+0x19B (32*4), a per-entry dword at +0x19C..+0x21B (32*4), count at +0x21C.
    char* m_StringArray2[32];         // +0x11C
    unsigned m_StringArray2Dword[32]; // +0x19C  per-entry value paired with StringArray2[i] -- retail
                                     // marshal/unmarshal round-trips this; it must not be dropped.
    int m_StringArray2Count;        // +0x21C
    unsigned m_DialogType;          // +0x220
    unsigned m_OfferID;             // +0x224
    unsigned m_OfferKind;           // +0x228
    FmtStr m_NameFmtStr;            // +0x22C  (FmtStr is 0x18, common_text.h)
    FmtStr m_DescFmtStr;            // +0x244
    unsigned m_RTCID;                // +0x25C retail trailing dword (source: CharacterBehaviorDescription's
                                    // own trailing dword right after DescFmtStr).
};

static_assert(offsetof(ScriptBehavior, m_BehaviorID) == 0x00, "ScriptBehavior+0x00 id");
static_assert(offsetof(ScriptBehavior, m_IDArray) == 0x18, "ScriptBehavior+0x18 ids");
static_assert(offsetof(ScriptBehavior, m_StringArray) == 0x98, "ScriptBehavior+0x98 strings");
static_assert(offsetof(ScriptBehavior, m_IDArrayCount) == 0x118, "ScriptBehavior+0x118 count");
static_assert(offsetof(ScriptBehavior, m_StringArray2) == 0x11C, "ScriptBehavior+0x11C strings 2");
static_assert(offsetof(ScriptBehavior, m_StringArray2Dword) == 0x19C, "ScriptBehavior+0x19C dwords 2");
static_assert(offsetof(ScriptBehavior, m_StringArray2Count) == 0x21C, "ScriptBehavior+0x21C count 2");
static_assert(offsetof(ScriptBehavior, m_NameFmtStr) == 0x22C, "ScriptBehavior+0x22C NameFmtStr");
static_assert(offsetof(ScriptBehavior, m_DescFmtStr) == 0x244, "ScriptBehavior+0x244 DescFmtStr");
static_assert(offsetof(ScriptBehavior, m_RTCID) == 0x25C, "ScriptBehavior+0x25C trailing dword");
static_assert(sizeof(ScriptBehavior) == 0x260, "ScriptBehavior must be 0x260");
