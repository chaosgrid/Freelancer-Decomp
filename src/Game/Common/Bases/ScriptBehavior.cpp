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

// The string slots (StringArray[i] / StringArray2[i]) own _strdup / MarshalBuffer::get_string
// heap copies that malloc_strfree releases. Only the first IdArrayCount entries of StringArray
// are ever freed (destroy, dtor, operator=, init all loop `i < [this+0x118]`), while all 32
// StringArray2 entries are freed unconditionally. Neither count is clamped to 32 in retail; the
// port clamps them in unmarshal, the only reader of peer data, and every other producer keeps
// them <= 32.

// .text:0632dcb0. The FmtStr members are zero-constructed inline, then clear() -- which only
// zeroes, never frees, so the uninitialised string slots are never touched.
ScriptBehavior::ScriptBehavior()
{
    Clear();
}

// .text:0632d760. A plain memberwise copy: the pointer arrays are block-copied, so the copy
// shares the source's strings; only the FmtStr members are deep-copied. Destroying both would
// free the shared strings twice -- retail's own hazard; no retail consumer calls this overload
// (Server.dll and freelancer.exe import only the default ctor, ordinal 417).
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
        m_StringArray[i] = other.m_StringArray[i];
    }
    IDArrayCount = other.IDArrayCount;
    for (int i = 0; i < 32; ++i)
    {
        m_StringArray2[i] = other.m_StringArray2[i];
    }
    for (int i = 0; i < 32; ++i)
    {
        StringArray2Dword[i] = other.StringArray2Dword[i];
    }
    StringArray2Count = other.StringArray2Count;
    DialogType = other.DialogType;
    OfferID = other.OfferID;
    OfferKind = other.OfferKind;
    RTCID = other.RTCID;
}

// .text:0632ddb0. destroy() inlined, then the compiler-generated ~FmtStr member destructors.
ScriptBehavior::~ScriptBehavior()
{
    Destroy();
}

// .text:0632e370. No self-assignment test: retail releases its own strings and FmtStr first
// (destroy() inlined) and then copies from Other.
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
        MallocStrcpy(&m_StringArray[i], other.m_StringArray[i]);
    }

    StringArray2Count = other.StringArray2Count;
    for (int i = 0; i < StringArray2Count; ++i)
    {
        MallocStrcpy(&m_StringArray2[i], other.m_StringArray2[i]);
        StringArray2Dword[i] = other.StringArray2Dword[i];
    }

    DialogType = other.DialogType;
    OfferID = other.OfferID;
    OfferKind = other.OfferKind;
    NameFmtStr = other.NameFmtStr;
    DescFmtStr = other.DescFmtStr;
    RTCID = other.RTCID;
    return *this;
}

// .text:0632de70. Resets every field without releasing anything: the string slots are only
// overwritten with 0, so a behaviour that still owns strings leaks them -- retail's contract,
// and what makes clear() safe to run from the default ctor on uninitialised slots. The FmtStr
// members are destroyed and then their 0x18 bytes zeroed.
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
        m_StringArray[i] = nullptr;
    }
    IDArrayCount = 0;
    for (int i = 0; i < 32; ++i)
    {
        m_StringArray2[i] = nullptr;
        StringArray2Dword[i] = 0;
    }
    StringArray2Count = 0;
    DialogType = 0;
    OfferID = 0;
    OfferKind = 0;
    NameFmtStr.Destroy();
    memset(&NameFmtStr, 0, sizeof(NameFmtStr));
    DescFmtStr.Destroy();
    memset(&DescFmtStr, 0, sizeof(DescFmtStr));
    RTCID = 0;
}

// .text:0632df20. Releases the owned strings and the FmtStr contents; counts and the other
// fields are left as they are.
void ScriptBehavior::Destroy()
{
    for (int i = 0; i < IDArrayCount; ++i)
    {
        MallocStrfree(&m_StringArray[i]);
    }
    for (int i = 0; i < 32; ++i)
    {
        MallocStrfree(&m_StringArray2[i]);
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

// .text:0632e530. Starts with destroy() inlined (StringArray freed for i < the old
// IdArrayCount) -- no clear(), no zeroing -- then copies the description. malloc_strcpy
// stores a null slot for a null source.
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
        MallocStrcpy(&m_StringArray[i], desc.StringArray[i]);
    }

    StringArray2Count = desc.StringArray2Count;
    for (int i = 0; i < StringArray2Count; ++i)
    {
        MallocStrcpy(&m_StringArray2[i], desc.StringArray2[i]);
        StringArray2Dword[i] = desc.StringArray2Dword[i];
    }

    DialogType = desc.DialogType;
    OfferID = desc.OfferID;
    OfferKind = desc.OfferKind;
    NameFmtStr = desc.NameFmtStr;
    DescFmtStr = desc.DescFmtStr;
    RTCID = desc.RtcID;
}

// .text:0632df90. Field order on the wire as retail; put_bool normalises to 0/1 itself.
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
        buf->PutString(m_StringArray[i]);
    }
    buf->PutVoid(&StringArray2Count, 4);
    for (int i = 0; i < StringArray2Count; ++i)
    {
        buf->PutString(m_StringArray2[i]);
        buf->PutVoid(&StringArray2Dword[i], 4);
    }
    buf->PutVoid(&DialogType, 4);
    buf->PutVoid(&OfferID, 4);
    buf->PutVoid(&OfferKind, 4);
    buf->PutFmtStr(NameFmtStr);
    buf->PutFmtStr(DescFmtStr);
    buf->PutVoid(&RTCID, 4);
}

// .text:0632e160. No clear(): every field is overwritten in place (string slots
// that still owned a string leak, as in retail). Each dword is read through one scratch slot
// (retail reuses its `param_1` stack cell), so when get_void has too few bytes left and
// writes nothing, the field receives the slot's previous content (initially the
// MarshalBuffer pointer itself). Deviation: the trailing +0x25c dword goes through a
// never-initialised stack cell in retail; the port starts it at 0 (differs only on a
// truncated buffer).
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
        m_StringArray[i] = buf->GetString();
    }
    buf->GetVoid(&scratch, 4);
    StringArray2Count = (int)scratch;
    // The same for the second pair (0632e28f): StringArray2Dword[32] is the count itself.
    if (StringArray2Count > 32)
        StringArray2Count = 32;
    for (int i = 0; i < StringArray2Count; ++i)
    {
        m_StringArray2[i] = buf->GetString();
        buf->GetVoid(&scratch, 4);
        StringArray2Dword[i] = scratch;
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
