// The base-side records: MissionVendorProperties and MissionVendorAcceptance,
// NewsBroadcastProperties, CharacterProperties, AmbientScriptInfo and AmbientScriptProperties,
// CostumeHint and BaseHint, and CBase.
//
// The property bags share one shape in retail: the constructor zero-constructs the FmtStr members
// inline and then runs clear() inlined; destroy() releases what the record owns and then runs
// clear() inlined; the destructor is destroy() inlined plus the members' ~FmtStr; operator= is
// destroy() inlined (no self test) followed by a memberwise copy. marshal and unmarshal take the
// MarshalBuffer unchecked.
//
// Retail: Common.dll.

#include "Archetypes/GoodsInternal.h" // AssignCostume
#include "Common/Object.h"        // CObject (CBase)
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"           // malloc_strcpy / malloc_wstrcpy and their frees

#include <cstdint>
#include <cstdlib>
#include <cstring>

using CmnGoods::AssignCostume;

// Helpers local to this file.
namespace
{
    // The per-member reset retail inlines into every clear(): FmtStr::destroy, then all six
    // dwords zeroed.
    void DestroyAndZero(FmtStr& text)
    {
        text.Destroy();
        memset(&text, 0, sizeof(text));
    }
} // namespace

// ---------------------------------------------------------------------------
// MissionVendorProperties
// ---------------------------------------------------------------------------

// .text:0631a770
MissionVendorProperties::MissionVendorProperties()
{
    Clear();
}

// .text:06308d10: memberwise.
MissionVendorProperties::MissionVendorProperties(MissionVendorProperties const& other)
    : m_Key(other.m_Key)
    , m_BaseID(other.m_BaseID)
    , m_OfferID(other.m_OfferID)
    , m_OfferKind(other.m_OfferKind)
    , m_MissionClass(other.m_MissionClass)
    , m_Title(other.m_Title)
    , m_Description(other.m_Description)
    , m_Briefing(other.m_Briefing)
    , m_IconTextureID(other.m_IconTextureID)
{
}

// .text:0631a890
MissionVendorProperties::~MissionVendorProperties()
{
    Destroy();
}

// .text:0631ac40: no self test.
MissionVendorProperties& MissionVendorProperties::operator=(MissionVendorProperties const& other)
{
    Destroy();
    m_Key = other.m_Key;
    m_BaseID = other.m_BaseID;
    m_OfferID = other.m_OfferID;
    m_OfferKind = other.m_OfferKind;
    m_MissionClass = other.m_MissionClass;
    m_Title = other.m_Title;
    m_Description = other.m_Description;
    m_Briefing = other.m_Briefing;
    m_IconTextureID = other.m_IconTextureID;
    return *this;
}

// .text:0631a970
void MissionVendorProperties::Clear()
{
    m_Key = -1;
    m_BaseID = 0;
    m_OfferID = 0;
    m_OfferKind = 0;
    m_MissionClass = 0;
    DestroyAndZero(m_Title);
    DestroyAndZero(m_Description);
    DestroyAndZero(m_Briefing);
    m_IconTextureID = 0;
}

// .text:0631a9d0. clear() releases the texts again, a no-op on an empty chain.
void MissionVendorProperties::Destroy()
{
    m_Title.Destroy();
    m_Description.Destroy();
    m_Briefing.Destroy();
    Clear();
}

unsigned long MissionVendorProperties::GetKey() const
{
    return (unsigned long)m_Key;
}

// .text:0631add0
char const* MissionVendorProperties::GetIconTexture() const
{
    switch (m_MissionClass)
    {
    case MISSION_CLASS_DESTROY: return "MIS_destroy";
    case MISSION_CLASS_DESTROY_INSTALLATION: return "MIS_destroyinstallation";
    case MISSION_CLASS_ASSASSINATE: return "MIS_assassinate";
    case MISSION_CLASS_DESTROY_CONTRABAND: return "MIS_destroycontraband";
    case MISSION_CLASS_BOUNTY_OFFER: return "MIS_bountyoffer";
    case MISSION_CLASS_RETRIEVE_MISSING_ITEM: return "MIS_retrievemissingitem";
    default: return nullptr;
    }
}

// .text:0631ad10
void MissionVendorProperties::Init(MissionVendorOfferDescription const& desc)
{
    Destroy();
    m_Key = -1;
    m_BaseID = desc.baseID;
    m_OfferID = desc.offerID;
    m_OfferKind = desc.offerKind;
    m_MissionClass = desc.missionClass;
    m_Title = desc.title;
    m_Description = desc.description;
    m_Briefing = desc.briefing;
    m_IconTextureID = desc.iconTextureID;
}

// .text:0631aa50
void MissionVendorProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&m_Key, 4);
    buf->PutVoid(&m_BaseID, 4);
    buf->PutVoid(&m_OfferID, 4);
    buf->PutVoid(&m_OfferKind, 4);
    buf->PutVoid(&m_MissionClass, 4);
    buf->PutFmtStr(m_Title);
    buf->PutFmtStr(m_Description);
    buf->PutFmtStr(m_Briefing);
    buf->PutVoid(&m_IconTextureID, 4);
}

// .text:0631ab00. Every dword before the texts goes through retail's own parameter stack cell
// (initially the MarshalBuffer pointer), so when get_void has too few bytes left the field
// receives the cell's previous content. IconTextureId goes through a never-initialised cell;
// the port starts that one at 0 (differs from retail only on a truncated buffer).
void MissionVendorProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, 4);
    m_Key = (int)scratch;
    buf->GetVoid(&scratch, 4);
    m_BaseID = scratch;
    buf->GetVoid(&scratch, 4);
    m_OfferID = scratch;
    buf->GetVoid(&scratch, 4);
    m_OfferKind = scratch;
    buf->GetVoid(&scratch, 4);
    m_MissionClass = scratch;
    m_Title = buf->GetFmtStr();
    m_Description = buf->GetFmtStr();
    m_Briefing = buf->GetFmtStr();
    unsigned int trailingScratch = 0;
    buf->GetVoid(&trailingScratch, 4);
    m_IconTextureID = trailingScratch;
}

// ---------------------------------------------------------------------------
// MissionVendorAcceptance
// ---------------------------------------------------------------------------

// .text:0631ae20
MissionVendorAcceptanceInfo::MissionVendorAcceptanceInfo()
{
    Clear();
}

// .text:06308da0: memberwise.
MissionVendorAcceptanceInfo::MissionVendorAcceptanceInfo(MissionVendorAcceptanceInfo const& other)
    : m_Key(other.m_Key)
    , m_TargetID(other.m_TargetID)
    , m_Accepted(other.m_Accepted)
    , m_Reason(other.m_Reason)
{
}

// .text:0631aeb0
MissionVendorAcceptanceInfo::~MissionVendorAcceptanceInfo()
{
    Destroy();
}

// .text:0631b080: no self test.
MissionVendorAcceptanceInfo& MissionVendorAcceptanceInfo::operator=(MissionVendorAcceptanceInfo const& other)
{
    Destroy();
    m_Key = other.m_Key;
    m_TargetID = other.m_TargetID;
    m_Accepted = other.m_Accepted;
    m_Reason = other.m_Reason;
    return *this;
}

// .text:0631af30
void MissionVendorAcceptanceInfo::Clear()
{
    m_Key = -1;
    m_TargetID = 0;
    m_Accepted = false;
    DestroyAndZero(m_Reason);
}

// .text:0631af60
void MissionVendorAcceptanceInfo::Destroy()
{
    m_Reason.Destroy();
    Clear();
}

// .text:0631af90
void MissionVendorAcceptanceInfo::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&m_Key, 4);
    buf->PutVoid(&m_TargetID, 4);
    buf->PutBool(m_Accepted);
    buf->PutFmtStr(m_Reason);
}

// .text:0631afe0. The same stack-cell quirk as MissionVendorProperties::unmarshal.
void MissionVendorAcceptanceInfo::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, 4);
    m_Key = (int)scratch;
    buf->GetVoid(&scratch, 4);
    m_TargetID = scratch;
    m_Accepted = buf->GetBool();
    m_Reason = buf->GetFmtStr();
}

// 0x06261d90
unsigned long MissionVendorAcceptanceInfo::GetKey() const
{
    return (unsigned long)m_Key;
}

// ---------------------------------------------------------------------------
// NewsBroadcastProperties
// ---------------------------------------------------------------------------

// .text:0631b0e0
NewsBroadcastProperties::NewsBroadcastProperties()
{
    Clear();
}

// .text:06308dd0: the compiler's memberwise copy -- LogoTexture is copied as a POINTER, not
// duplicated, although destroy() frees it: destroying both the copy and the original frees the
// string twice, as in retail. No retail module calls this constructor.
NewsBroadcastProperties::NewsBroadcastProperties(NewsBroadcastProperties const& other)
    : m_Key(other.m_Key)
    , m_BaseID(other.m_BaseID)
    , m_Breaking(other.m_Breaking)
    , m_Autoselect(other.m_Autoselect)
    , m_Icon(other.m_Icon)
    , m_CategoryName(other.m_CategoryName)
    , m_Headline(other.m_Headline)
    , m_Text(other.m_Text)
    , m_LogoTexture(other.m_LogoTexture)
    , m_AudioID(other.m_AudioID)
{
}

// .text:0631b210
NewsBroadcastProperties::~NewsBroadcastProperties()
{
    Destroy();
}

// .text:0631b5c0: LogoTexture is duplicated here (unlike the copy ctor); no self test.
NewsBroadcastProperties& NewsBroadcastProperties::operator=(NewsBroadcastProperties const& other)
{
    Destroy();
    m_Key = other.m_Key;
    m_BaseID = other.m_BaseID;
    m_Breaking = other.m_Breaking;
    m_Autoselect = other.m_Autoselect;
    m_Icon = other.m_Icon;
    m_CategoryName = other.m_CategoryName;
    m_Headline = other.m_Headline;
    m_Text = other.m_Text;
    MallocStrcpy(&m_LogoTexture, other.m_LogoTexture);
    m_AudioID = other.m_AudioID;
    return *this;
}

// .text:0631b300. The texts are released and zeroed; LogoTexture is only set to null (not
// freed), so clear() on a record that still owns one leaks it, as in retail.
void NewsBroadcastProperties::Clear()
{
    m_Key = -1;
    m_BaseID = 0;
    m_Breaking = false;
    m_Autoselect = false;
    m_Icon = 0;
    DestroyAndZero(m_CategoryName);
    DestroyAndZero(m_Headline);
    DestroyAndZero(m_Text);
    m_LogoTexture = nullptr;
    m_AudioID = 0;
}

// .text:0631b360
void NewsBroadcastProperties::Destroy()
{
    m_CategoryName.Destroy();
    m_Headline.Destroy();
    m_Text.Destroy();
    MallocStrfree(&m_LogoTexture);
    Clear();
}

unsigned long NewsBroadcastProperties::GetKey() const
{
    return (unsigned long)m_Key;
}

// .text:0631b790
char const* NewsBroadcastProperties::GetLogoTexture() const
{
    return (m_LogoTexture != nullptr) ? m_LogoTexture : "genericnews";
}

// .text:0631b6a0. No test of audioName (CreateID maps null to 0).
void NewsBroadcastProperties::Init(NewsBroadcastDescription const& desc)
{
    Destroy();
    m_Key = -1;
    m_BaseID = desc.baseID;
    m_Breaking = desc.breaking;
    m_Autoselect = desc.autoselect;
    m_Icon = desc.icon;
    m_CategoryName = desc.categoryName;
    m_Headline = desc.headline;
    m_Text = desc.text;
    MallocStrcpy(&m_LogoTexture, desc.logoTexture);
    m_AudioID = CreateID(desc.audioName);
}

// .text:0631b3f0
void NewsBroadcastProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&m_Key, 4);
    buf->PutVoid(&m_BaseID, 4);
    buf->PutBool(m_Breaking);
    buf->PutBool(m_Autoselect);
    buf->PutVoid(&m_Icon, 4);
    buf->PutFmtStr(m_CategoryName);
    buf->PutFmtStr(m_Headline);
    buf->PutFmtStr(m_Text);
    buf->PutString(m_LogoTexture);
    buf->PutFLID(m_AudioID);
}

// .text:0631b490. The same stack-cell quirk as MissionVendorProperties::unmarshal. LogoTexture
// is overwritten without freeing a previous string.
void NewsBroadcastProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, 4);
    m_Key = (int)scratch;
    buf->GetVoid(&scratch, 4);
    m_BaseID = scratch;
    m_Breaking = buf->GetBool();
    m_Autoselect = buf->GetBool();
    buf->GetVoid(&scratch, 4);
    m_Icon = scratch;
    m_CategoryName = buf->GetFmtStr();
    m_Headline = buf->GetFmtStr();
    m_Text = buf->GetFmtStr();
    m_LogoTexture = buf->GetString();
    m_AudioID = buf->GetFLID();
}

// ---------------------------------------------------------------------------
// CharacterProperties
// ---------------------------------------------------------------------------

// .text:0632d890. The inline Costume constructor zeroes the four part ids and the accessory
// count; retail leaves Cost.m_AccessoryIDs uninitialised, the port zeroes them too.
CharacterProperties::CharacterProperties()
    : m_Key(0)
    , m_SessionID(0)
    , m_RoomID(0)
    , m_NameIDs(0)
    , m_FactionID(0xffffffff)
    , m_NameWide(nullptr)
    , m_NameAnsi(nullptr)
    , m_CharType(0)
    , m_Posture(0)
    , m_Script(nullptr)
    , m_BehaviorID(0xffffffff)
    , m_VoiceID(0)
{
    memset(&m_Cost, 0, sizeof(m_Cost));
}

// .text:0632d8d0 (one body with destroy()).
CharacterProperties::~CharacterProperties()
{
    Destroy();
}

// .text:0632db50: no self test and no destroy(): the strings are duplicated over the old
// pointers without freeing them (malloc_strcpy never frees), and the Costume goes through its
// inline operator= (the count-bounded copy).
CharacterProperties& CharacterProperties::operator=(CharacterProperties const& other)
{
    m_Key = other.m_Key;
    m_SessionID = other.m_SessionID;
    m_RoomID = other.m_RoomID;
    m_NameIDs = other.m_NameIDs;
    m_FactionID = other.m_FactionID;
    MallocWstrcpy(&m_NameWide, other.m_NameWide);
    MallocStrcpy(&m_NameAnsi, other.m_NameAnsi);
    m_CharType = other.m_CharType;
    m_Posture = other.m_Posture;
    AssignCostume(m_Cost, other.m_Cost);
    MallocStrcpy(&m_Script, other.m_Script);
    m_BehaviorID = other.m_BehaviorID;
    m_VoiceID = other.m_VoiceID;
    return *this;
}

// 0632d8d0 (ICF-shared with ~CharacterProperties). Frees +0x14 (malloc_wstrfree is the same VA
// as malloc_strfree), +0x18 and +0x58; no other field is touched.
void CharacterProperties::Destroy()
{
    MallocWstrfree(&m_NameWide);
    MallocStrfree(&m_NameAnsi);
    MallocStrfree(&m_Script);
    m_NameWide = nullptr;
    m_Script = nullptr;
    m_NameAnsi = nullptr;
}

unsigned long CharacterProperties::GetKey() const
{
    return m_Key;
}

// .text:0632dc10. No destroy(): m_NameWide is set to null and the two strings are duplicated
// over the old pointers, so init() on a populated record leaks them, as in retail.
void CharacterProperties::Init(CharacterDescription const& desc)
{
    m_Key = 0;
    m_SessionID = 0;
    m_RoomID = desc.roomID;
    m_NameIDs = desc.nameIDs;
    m_FactionID = desc.factionID;
    m_NameWide = nullptr;
    MallocStrcpy(&m_NameAnsi, desc.location);
    m_CharType = 0;
    m_Posture = 0;
    AssignCostume(m_Cost, desc.cost);
    MallocStrcpy(&m_Script, desc.script);
    m_BehaviorID = desc.behaviorID;
    m_VoiceID = desc.voiceID;
}

// .text:0632d910
void CharacterProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&m_Key, 4);
    buf->PutVoid(&m_SessionID, 4);
    buf->PutVoid(&m_RoomID, 4);
    buf->PutVoid(&m_NameIDs, 4);
    buf->PutVoid(&m_FactionID, 4);
    buf->PutWstring(m_NameWide);
    buf->PutCostume(m_Cost);
    buf->PutString(m_Script);
    buf->PutVoid(&m_BehaviorID, 4);
    buf->PutString(m_NameAnsi);
    buf->PutVoid(&m_CharType, 4);
    buf->PutVoid(&m_Posture, 4);
    buf->PutVoid(&m_VoiceID, 4);
}

// .text:0632da10. The same stack-cell quirk as MissionVendorProperties::unmarshal. The strings
// are overwritten without freeing previous ones.
void CharacterProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, 4);
    m_Key = scratch;
    buf->GetVoid(&scratch, 4);
    m_SessionID = scratch;
    buf->GetVoid(&scratch, 4);
    m_RoomID = scratch;
    buf->GetVoid(&scratch, 4);
    m_NameIDs = scratch;
    buf->GetVoid(&scratch, 4);
    m_FactionID = scratch;
    m_NameWide = buf->GetWstring();
    AssignCostume(m_Cost, buf->GetCostume());
    m_Script = buf->GetString();
    buf->GetVoid(&scratch, 4);
    m_BehaviorID = scratch;
    m_NameAnsi = buf->GetString();
    buf->GetVoid(&scratch, 4);
    m_CharType = scratch;
    buf->GetVoid(&scratch, 4);
    m_Posture = scratch;
    buf->GetVoid(&scratch, 4);
    m_VoiceID = scratch;
}

// ---------------------------------------------------------------------------
// AmbientScriptInfo
// ---------------------------------------------------------------------------

// 0x06274130
AmbientScriptInfo::AmbientScriptInfo()
    : m_Type(0)
    , m_Path(nullptr)
    , m_Priority(0)
{
}

// 0x06274140 (shared with destroy): nothing but Path is touched.
AmbientScriptInfo::~AmbientScriptInfo()
{
    MallocStrfree(&m_Path);
}

// 0x062ee230: the string pointer is dropped, not freed.
void AmbientScriptInfo::Clear()
{
    m_Type = 0;
    m_Path = nullptr;
    m_Priority = 0;
}

// 0x06274140, the dtor's body.
void AmbientScriptInfo::Destroy()
{
    MallocStrfree(&m_Path);
}

// ---------------------------------------------------------------------------
// AmbientScriptProperties
// ---------------------------------------------------------------------------

// .text:0631b7a0
AmbientScriptProperties::AmbientScriptProperties()
    : m_Key(-1)
    , m_RoomID(0)
    , m_ScriptID(0)
    , m_Flag(true)
    , m_Name(nullptr)
{
}

// .text:0631b7c0 (one body with destroy()).
AmbientScriptProperties::~AmbientScriptProperties()
{
    Destroy();
}

// .text:0631b7f0. Name is set to null, not freed.
void AmbientScriptProperties::Clear()
{
    m_Key = -1;
    m_RoomID = 0;
    m_ScriptID = 0;
    m_Flag = true;
    m_Name = nullptr;
}

// .text:0631b7c0
void AmbientScriptProperties::Destroy()
{
    MallocStrfree(&m_Name);
    Clear();
}

// 0x06261d90 (ICF-folded with BaseData::get_base_id and other first-dword getters).
unsigned long AmbientScriptProperties::GetKey() const
{
    return (unsigned long)m_Key;
}

// .text:0631b8e0. With no self test, self-assignment frees Name before reading Other.Name,
// which is then null.
AmbientScriptProperties& AmbientScriptProperties::operator=(AmbientScriptProperties const& other)
{
    Destroy();
    m_Key = other.m_Key;
    m_RoomID = other.m_RoomID;
    m_ScriptID = other.m_ScriptID;
    m_Flag = other.m_Flag;
    MallocStrcpy(&m_Name, other.m_Name);
    return *this;
}

// .text:0631b930. Key becomes 0 here (clear() makes it -1); Server's
// RoomEntry::CreateAmbientScript (FUN_06d12520) stores the real handle afterwards. The
// flag is the low byte of Desc.Flags; the port's bool normalises a byte other than 0/1 to 1
// -- every producer (Content's ambient-scene actions) passes 0.
void AmbientScriptProperties::Init(AmbientScriptDescription const& desc)
{
    MallocStrfree(&m_Name);
    m_RoomID = 0;
    m_ScriptID = 0;
    m_Key = 0;
    m_Flag = true;
    m_RoomID = desc.roomID;
    m_ScriptID = desc.scriptID;
    m_Flag = (unsigned char)desc.flags != 0;
    MallocStrcpy(&m_Name, desc.name);
}

// .text:0631b810
void AmbientScriptProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&m_Key, 4);
    buf->PutVoid(&m_RoomID, 4);
    buf->PutVoid(&m_ScriptID, 4);
    buf->PutBool(m_Flag);
    buf->PutString(m_Name);
}

// .text:0631b880. The same stack-cell quirk as MissionVendorProperties::unmarshal. Name is
// overwritten without freeing a previous string.
void AmbientScriptProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, 4);
    m_Key = (int)scratch;
    buf->GetVoid(&scratch, 4);
    m_RoomID = scratch;
    buf->GetVoid(&scratch, 4);
    m_ScriptID = scratch;
    m_Flag = buf->GetBool();
    m_Name = buf->GetString();
}

// ---------------------------------------------------------------------------
// CostumeHint / BaseHint
// ---------------------------------------------------------------------------

// .text:06311370. Retail leaves Cost.m_AccessoryIDs uninitialised; the port zeroes them.
CCostumeHint::CCostumeHint()
{
    memset(&m_Cost, 0, sizeof(m_Cost));
    m_Kind = 1;
}

// .text:06311280: all thirteen Costume dwords are copied (not count-bounded).
CCostumeHint::CCostumeHint(CCostumeHint const& other)
    : CBaseHint(other)
    , m_Cost(other.m_Cost)
{
}

CCostumeHint::~CCostumeHint()
{
}

// .text:063112b0: the Costume's count-bounded operator=. No self test, no bound on the count.
CCostumeHint& CCostumeHint::operator=(CCostumeHint const& other)
{
    m_Kind = other.m_Kind;
    AssignCostume(m_Cost, other.m_Cost);
    return *this;
}

void CCostumeHint::AssignCost(Costume const& source)
{
    m_Cost.m_PartIDs[0] = source.m_PartIDs[0];
    m_Cost.m_PartIDs[1] = source.m_PartIDs[1];
    m_Cost.m_PartIDs[2] = source.m_PartIDs[2];
    m_Cost.m_PartIDs[3] = source.m_PartIDs[3];
    m_Cost.m_AccessoryCount = source.m_AccessoryCount;
    for (int index = 0; index < (int)source.m_AccessoryCount; ++index)
        m_Cost.m_AccessoryIDs[index] = source.m_AccessoryIDs[index];
}

// 063113a0. Neither pointer is tested. CleanUp frees the block.
unsigned CCostumeHint::Serialize(unsigned char** outBuf)
{
    unsigned char* buf = new unsigned char[sizeof(Costume)];
    memcpy(buf, &m_Cost, sizeof(Costume));
    *outBuf = buf;
    return sizeof(Costume);
}

// 063113d0. No test of Buf or of Size: Size above 0x34 runs past the Costume, as in retail.
void CCostumeHint::UnSerialize(unsigned char* buf, unsigned size)
{
    memcpy(&m_Cost, buf, size);
}

// 06311400
void CCostumeHint::CleanUp(unsigned char* buf)
{
    if (buf != nullptr)
        delete[] buf;
}

// .text:063111e0. Retail leaves Kind uninitialised; the port zeroes it.
CBaseHint::CBaseHint()
    : m_Kind(0)
{
}

// .text:063111f0
CBaseHint::CBaseHint(CBaseHint const& other)
    : m_Kind(other.m_Kind)
{
}

CBaseHint::~CBaseHint()
{
}

// .text:06325980 (ICF-shared with CBase / ImageNode / ... operator=), no self test.
CBaseHint& CBaseHint::operator=(CBaseHint const& other)
{
    m_Kind = other.m_Kind;
    return *this;
}

// ---------------------------------------------------------------------------
// CBase
// ---------------------------------------------------------------------------

// .text:062a8250
CBase::CBase()
    : m_Object(nullptr)
{
}

// .text:062a8260
CBase::CBase(CBase const& other)
    : m_Object(other.m_Object)
{
}

CBase::~CBase()
{
}

// .text:06325980 (ICF-shared, see BaseHint::operator=).
CBase& CBase::operator=(CBase const& other)
{
    m_Object = other.m_Object;
    return *this;
}

void CBase::Advise(bool flag)
{
    // ICF-folded with CostumeDescriptions::warn: no-op in retail.
    (void)flag;
}

void CBase::Cobject(CObject* obj)
{
    m_Object = obj;
}

CObject* CBase::Cobject() const
{
    return m_Object;
}

long CBase::GetIndex() const
{
    // .text:062a82e0: Object's EngineInstanceId (EngineObject+0x04), not a field of CBase
    // itself; no null test.
    return m_Object->GetIndex();
}

void CBase::NotifyOfDestruction(void* ptr)
{
    // ICF-folded with CostumeDescriptions::warn: no-op in retail.
    (void)ptr;
}
