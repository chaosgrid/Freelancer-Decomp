// ScriptBehavior: the description of a base character's script behavior, with its copy,
// clear, destroy, init, marshal and unmarshal.
//
// It holds the ids, strings and dialogue and offer settings of one character behavior record
// (pub::GF::CharacterBehaviorCreate); it is not one of the AI behaviors. The class is declared
// in IObjInspectImpl.h.
//
// Retail: Common.dll, class ScriptBehavior.

#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"
#include "Common/CmnMisc.h" // malloc_strcpy / malloc_strfree -- ScriptBehavior string slots

#include <cstring>

// ============================================================================
// ScriptBehavior
// ============================================================================

// The string slots (StringArray[i] / ScriptFiles[i]) own _strdup / MarshalBuffer::get_string
// heap copies that malloc_strfree releases. Only the first IdArrayCount entries of StringArray
// are ever freed (destroy, dtor, operator=, init all loop `i < [this+0x118]`), while all 32
// ScriptFiles entries are freed unconditionally. Neither count is clamped to 32 in retail; the
// port clamps them in unmarshal, the only reader of peer data, and every other producer keeps
// them <= 32.

// The FmtStr members are zero-constructed inline, then clear() -- which only
// zeroes, never frees, so the uninitialised string slots are never touched.
// Retail: 0x0632dcb0
ScriptBehavior::ScriptBehavior()
{
    Clear();
}

// A plain memberwise copy: the pointer arrays are block-copied, so the copy
// shares the source's strings; only the FmtStr members are deep-copied. Destroying both would
// free the shared strings twice -- retail's own hazard; no retail consumer calls this overload
// (Server.dll and freelancer.exe import only the default ctor, ordinal 417).
// Retail: 0x0632d760
ScriptBehavior::ScriptBehavior(ScriptBehavior const& other)
    : NameFmtStr(other.NameFmtStr)
    , DescFmtStr(other.DescFmtStr)
{
    BehaviorID = other.BehaviorID;
    LocationID = other.LocationID;
    ApplySpatial = other.ApplySpatial;
    Autoplay = other.Autoplay;
    GenericScript = other.GenericScript;
    RelocateLocationID = other.RelocateLocationID;
    StartRoomLocationID = other.StartRoomLocationID;
    BindSingleCharacter = other.BindSingleCharacter;
    for (int i = 0; i < 32; ++i)
    {
        IDArray[i] = other.IDArray[i];
    }
    for (int i = 0; i < 32; ++i)
    {
        StringArray[i] = other.StringArray[i];
    }
    IDArrayCount = other.IDArrayCount;
    for (int i = 0; i < 32; ++i)
    {
        ScriptFiles[i] = other.ScriptFiles[i];
    }
    for (int i = 0; i < 32; ++i)
    {
        ScriptKinds[i] = other.ScriptKinds[i];
    }
    ScriptCount = other.ScriptCount;
    DialogType = other.DialogType;
    OfferID = other.OfferID;
    OfferKind = other.OfferKind;
    RTCID = other.RTCID;
}

// destroy() inlined, then the compiler-generated ~FmtStr member destructors.
// Retail: 0x0632ddb0
ScriptBehavior::~ScriptBehavior()
{
    Destroy();
}

// No self-assignment test: retail releases its own strings and FmtStr first
// (destroy() inlined) and then copies from Other.
// Retail: 0x0632e370
ScriptBehavior& ScriptBehavior::operator=(ScriptBehavior const& other)
{
    Destroy();
    BehaviorID = other.BehaviorID;
    LocationID = other.LocationID;
    ApplySpatial = other.ApplySpatial;
    Autoplay = other.Autoplay;
    GenericScript = other.GenericScript;
    RelocateLocationID = other.RelocateLocationID;
    StartRoomLocationID = other.StartRoomLocationID;
    BindSingleCharacter = other.BindSingleCharacter;

    IDArrayCount = other.IDArrayCount;
    for (int i = 0; i < IDArrayCount; ++i)
    {
        IDArray[i] = other.IDArray[i];
        MallocStrcpy(&StringArray[i], other.StringArray[i]);
    }

    ScriptCount = other.ScriptCount;
    for (int i = 0; i < ScriptCount; ++i)
    {
        MallocStrcpy(&ScriptFiles[i], other.ScriptFiles[i]);
        ScriptKinds[i] = other.ScriptKinds[i];
    }

    DialogType = other.DialogType;
    OfferID = other.OfferID;
    OfferKind = other.OfferKind;
    NameFmtStr = other.NameFmtStr;
    DescFmtStr = other.DescFmtStr;
    RTCID = other.RTCID;
    return *this;
}

// Resets every field without releasing anything: the string slots are only
// overwritten with 0, so a behaviour that still owns strings leaks them -- retail's contract,
// and what makes clear() safe to run from the default ctor on uninitialised slots. The FmtStr
// members are destroyed and then their 0x18 bytes zeroed.
// Retail: 0x0632de70
void ScriptBehavior::Clear()
{
    ApplySpatial = 1;
    GenericScript = 1;
    BindSingleCharacter = 1;
    BehaviorID = -1;
    LocationID = 0;
    Autoplay = 0;
    RelocateLocationID = 0;
    StartRoomLocationID = 0;
    for (int i = 0; i < 32; ++i)
    {
        IDArray[i] = 0;
        StringArray[i] = nullptr;
    }
    IDArrayCount = 0;
    for (int i = 0; i < 32; ++i)
    {
        ScriptFiles[i] = nullptr;
        ScriptKinds[i] = 0;
    }
    ScriptCount = 0;
    DialogType = 0;
    OfferID = 0;
    OfferKind = 0;
    NameFmtStr.Destroy();
    memset(&NameFmtStr, 0, sizeof(NameFmtStr));
    DescFmtStr.Destroy();
    memset(&DescFmtStr, 0, sizeof(DescFmtStr));
    RTCID = 0;
}

// Releases the owned strings and the FmtStr contents; counts and the other
// fields are left as they are.
// Retail: 0x0632df20
void ScriptBehavior::Destroy()
{
    for (int i = 0; i < IDArrayCount; ++i)
    {
        MallocStrfree(&StringArray[i]);
    }
    for (int i = 0; i < 32; ++i)
    {
        MallocStrfree(&ScriptFiles[i]);
    }
    NameFmtStr.Destroy();
    DescFmtStr.Destroy();
}

unsigned long ScriptBehavior::GetKey() const
{
    // .text:06261d90 (export 2848, ICF-folded with a dozen trivial getters): the dword at
    // +0x00, BehaviorId.
    return (unsigned long)BehaviorID;
}

// Starts with destroy() inlined (StringArray freed for i < the old
// IdArrayCount) -- no clear(), no zeroing -- then copies the description. malloc_strcpy
// stores a null slot for a null source.
// Retail: 0x0632e530
void ScriptBehavior::Init(CharacterBehaviorDescription const& desc)
{
    Destroy();
    BehaviorID = -1;
    LocationID = (unsigned)desc.LocationID;
    ApplySpatial = desc.ApplySpatial;
    Autoplay = desc.Autoplay;
    GenericScript = desc.GenericScript;
    RelocateLocationID = desc.RelocateLocationID;
    StartRoomLocationID = desc.StartRoomLocationID;
    BindSingleCharacter = desc.BindSingleCharacter;

    IDArrayCount = desc.IDArrayCount;
    for (int i = 0; i < IDArrayCount; ++i)
    {
        IDArray[i] = desc.IDArray[i];
        MallocStrcpy(&StringArray[i], desc.StringArray[i]);
    }

    ScriptCount = desc.ScriptCount;
    for (int i = 0; i < ScriptCount; ++i)
    {
        MallocStrcpy(&ScriptFiles[i], desc.ScriptFiles[i]);
        ScriptKinds[i] = desc.ScriptKinds[i];
    }

    DialogType = desc.DialogType;
    OfferID = desc.OfferID;
    OfferKind = desc.OfferKind;
    NameFmtStr = desc.NameFmtStr;
    DescFmtStr = desc.DescFmtStr;
    RTCID = desc.RtcID;
}

// Field order on the wire as retail; put_bool normalises to 0/1 itself.
// Retail: 0x0632df90
void ScriptBehavior::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&BehaviorID, 4);
    buf->PutVoid(&LocationID, 4);
    buf->PutBool(ApplySpatial != 0);
    buf->PutBool(Autoplay != 0);
    buf->PutBool(GenericScript != 0);
    buf->PutVoid(&RelocateLocationID, 4);
    buf->PutVoid(&StartRoomLocationID, 4);
    buf->PutBool(BindSingleCharacter != 0);
    buf->PutVoid(&IDArrayCount, 4);
    for (int i = 0; i < IDArrayCount; ++i)
    {
        buf->PutVoid(&IDArray[i], 4);
        buf->PutString(StringArray[i]);
    }
    buf->PutVoid(&ScriptCount, 4);
    for (int i = 0; i < ScriptCount; ++i)
    {
        buf->PutString(ScriptFiles[i]);
        buf->PutVoid(&ScriptKinds[i], 4);
    }
    buf->PutVoid(&DialogType, 4);
    buf->PutVoid(&OfferID, 4);
    buf->PutVoid(&OfferKind, 4);
    buf->PutFmtStr(NameFmtStr);
    buf->PutFmtStr(DescFmtStr);
    buf->PutVoid(&RTCID, 4);
}

// No clear(): every field is overwritten in place (string slots
// that still owned a string leak, as in retail). Each dword is read through one scratch slot
// (retail reuses its `param_1` stack cell), so when get_void has too few bytes left and
// writes nothing, the field receives the slot's previous content (initially the
// MarshalBuffer pointer itself). Deviation: the trailing +0x25c dword goes through a
// never-initialised stack cell in retail; the port starts it at 0 (differs only on a
// truncated buffer).
// Retail: 0x0632e160
void ScriptBehavior::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)reinterpret_cast<uintptr_t>(buf);

    buf->GetVoid(&scratch, 4);
    BehaviorID = (int)scratch;
    buf->GetVoid(&scratch, 4);
    LocationID = scratch;
    ApplySpatial = buf->GetBool();
    Autoplay = buf->GetBool();
    GenericScript = buf->GetBool();
    buf->GetVoid(&scratch, 4);
    RelocateLocationID = scratch;
    buf->GetVoid(&scratch, 4);
    StartRoomLocationID = scratch;
    BindSingleCharacter = buf->GetBool();
    buf->GetVoid(&scratch, 4);
    IDArrayCount = (int)scratch;
    // Retail reads IdArrayCount entries into the 32-entry arrays and re-reads the bound from the
    // object each pass (0632e23f), so the 33rd string pointer lands on the count. The port reads
    // at most 32.
    if (IDArrayCount > 32)
        IDArrayCount = 32;
    for (int i = 0; i < IDArrayCount; ++i)
    {
        buf->GetVoid(&scratch, 4);
        IDArray[i] = scratch;
        StringArray[i] = buf->GetString();
    }
    buf->GetVoid(&scratch, 4);
    ScriptCount = (int)scratch;
    // The same for the second pair (0632e28f): ScriptKinds[32] is the count itself.
    if (ScriptCount > 32)
        ScriptCount = 32;
    for (int i = 0; i < ScriptCount; ++i)
    {
        ScriptFiles[i] = buf->GetString();
        buf->GetVoid(&scratch, 4);
        ScriptKinds[i] = scratch;
    }
    buf->GetVoid(&scratch, 4);
    DialogType = scratch;
    buf->GetVoid(&scratch, 4);
    OfferID = scratch;
    buf->GetVoid(&scratch, 4);
    OfferKind = scratch;
    NameFmtStr = buf->GetFmtStr();
    DescFmtStr = buf->GetFmtStr();
    unsigned int trailingScratch = 0;
    buf->GetVoid(&trailingScratch, 4);
    RTCID = trailingScratch;
}
