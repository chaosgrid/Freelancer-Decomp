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
enum ECharacterDialogType
{
    kDialogBlowoff = 0,
    kDialogBribe = 1,
    kDialogRumor = 2,
    kDialogMission = 3,
    kDialogInfo = 4,
    kDialogStory = 5,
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
        : LocationId(0), bApplySpatial(1), bAutoplay(0), bGenericScript(1), RelocateLocationId(0), StartRoomLocationId(0), bBindSingleCharacter(1),
          IdArrayCount(0), StringArray2Count(0), DialogType(0), OfferId(0), OfferKind(0),
          RtcId(0), Filter(0)
    {
        for (int Index = 0; Index < 32; ++Index)
        {
            StringArray2[Index] = nullptr;
            StringArray2Dword[Index] = 0;
        }
    }
    // Content.dll FUN_06eacae0 (callers 06f011cb and the inlined copy at 06ea9e86-06ea9ecc):
    // FmtStr::destroy on +0x228 then +0x240, then the members' ~FmtStr (+0x240, +0x228).
    ~CharacterBehaviorDescription()
    {
        NameFmtStr.destroy();
        DescFmtStr.destroy();
    }

    int LocationId;               // +0x00 → this+0x04
    unsigned char bApplySpatial;  // +0x04 → this[8]
    unsigned char bAutoplay;      // +0x05 → this[9]
    unsigned char bGenericScript; // +0x06 → this[10]
    unsigned char Pad07;
    unsigned RelocateLocationId;  // +0x08 → this+0x0C
    unsigned StartRoomLocationId; // +0x0C → this+0x10
    unsigned char bBindSingleCharacter; // +0x10 → this[0x14]
    unsigned char Pad11[3];
    unsigned IdArray[32];         // +0x14 .. +0x93
    char const* StringArray[32];  // +0x94 .. +0x113
    int IdArrayCount;             // +0x114
    char const* StringArray2[32]; // +0x118 .. +0x197
    unsigned StringArray2Dword[32]; // +0x198 .. +0x217
    int StringArray2Count;        // +0x218
    unsigned DialogType;          // +0x21C
    unsigned OfferId;             // +0x220 echoed by the client in IServer::MissionResponse
    unsigned OfferKind;           // +0x224 pub::Controller::EMissionOfferKind
    FmtStr NameFmtStr;            // +0x228
    FmtStr DescFmtStr;            // +0x240
    unsigned RtcId;               // +0x258  retail trailing dword, copied into ScriptBehavior::Field25c
    // +0x25C. pub::GF::CharacterBehaviorCreate reads it
    // (Server.dll .text:06d18043 `MOV EAX,[ESI+0x25c]`) and passes it on as the
    // behaviour record's session filter (FUN_06d122f0 .text:06d12452). init()
    // does not read it.
    unsigned Filter;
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
    ScriptBehavior(ScriptBehavior const& Other);
    ~ScriptBehavior();
    ScriptBehavior& operator=(ScriptBehavior const& Other);

    void clear();
    void destroy();
    // ?get_key@ScriptBehavior@@QBEKXZ -- returns `unsigned long` (K), not `unsigned int`.
    unsigned long get_key() const;
    void init(CharacterBehaviorDescription const& Desc);
    void marshal(MarshalBuffer* Buf) const;
    void unmarshal(MarshalBuffer* Buf);

public:
    int BehaviorId;               // +0x00  default -1
    unsigned LocationId;          // +0x04
    unsigned char bApplySpatial;  // +0x08  default 1
    unsigned char bAutoplay;      // +0x09
    unsigned char bGenericScript; // +0x0A  default 1
    unsigned char Pad0b;
    unsigned RelocateLocationId;  // +0x0C
    unsigned StartRoomLocationId; // +0x10
    unsigned char bBindSingleCharacter; // +0x14  default 1
    unsigned char Pad15[3];
    // Two parallel arrays of 0x20 entries each:
    //   ids at +0x18..+0x94 (32 * 4 = 0x80)
    //   strings at +0x98..+0x114 (32 * 4 = 0x80)
    unsigned IdArray[32];         // +0x18
    char* StringArray[32];        // +0x98
    int IdArrayCount;             // +0x118
    // Second pair of arrays -- corrected against ScriptBehavior::init/marshal/unmarshal/operator=
    // decompilation (@ 0xCE530/0xCDF90/0xCE160/0xCE370). The previous "Opaque11c[0xa0]" guess
    // was oversized and mis-sited StringArray2; retail actually keeps:
    //   strings at +0x11C..+0x19B (32*4), a per-entry dword at +0x19C..+0x21B (32*4), count at +0x21C.
    char* StringArray2[32];         // +0x11C
    unsigned StringArray2Dword[32]; // +0x19C  per-entry value paired with StringArray2[i] -- retail
                                     // marshal/unmarshal round-trips this; it must not be dropped.
    int StringArray2Count;        // +0x21C
    unsigned DialogType;          // +0x220
    unsigned OfferId;             // +0x224
    unsigned OfferKind;           // +0x228
    FmtStr NameFmtStr;            // +0x22C  (FmtStr is 0x18, common_text.h)
    FmtStr DescFmtStr;            // +0x244
    unsigned RtcId;                // +0x25C retail trailing dword (source: CharacterBehaviorDescription's
                                    // own trailing dword right after DescFmtStr).
};

static_assert(offsetof(ScriptBehavior, BehaviorId) == 0x00, "ScriptBehavior+0x00 id");
static_assert(offsetof(ScriptBehavior, IdArray) == 0x18, "ScriptBehavior+0x18 ids");
static_assert(offsetof(ScriptBehavior, StringArray) == 0x98, "ScriptBehavior+0x98 strings");
static_assert(offsetof(ScriptBehavior, IdArrayCount) == 0x118, "ScriptBehavior+0x118 count");
static_assert(offsetof(ScriptBehavior, StringArray2) == 0x11C, "ScriptBehavior+0x11C strings 2");
static_assert(offsetof(ScriptBehavior, StringArray2Dword) == 0x19C, "ScriptBehavior+0x19C dwords 2");
static_assert(offsetof(ScriptBehavior, StringArray2Count) == 0x21C, "ScriptBehavior+0x21C count 2");
static_assert(offsetof(ScriptBehavior, NameFmtStr) == 0x22C, "ScriptBehavior+0x22C NameFmtStr");
static_assert(offsetof(ScriptBehavior, DescFmtStr) == 0x244, "ScriptBehavior+0x244 DescFmtStr");
static_assert(offsetof(ScriptBehavior, RtcId) == 0x25C, "ScriptBehavior+0x25C trailing dword");
static_assert(sizeof(ScriptBehavior) == 0x260, "ScriptBehavior must be 0x260");
