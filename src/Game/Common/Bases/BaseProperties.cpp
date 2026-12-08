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
    : Key(other.Key)
    , BaseID(other.BaseID)
    , OfferID(other.OfferID)
    , OfferKind(other.OfferKind)
    , MissionClass(other.MissionClass)
    , Title(other.Title)
    , Description(other.Description)
    , Briefing(other.Briefing)
    , IconTextureID(other.IconTextureID)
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
    Key = other.Key;
    BaseID = other.BaseID;
    OfferID = other.OfferID;
    OfferKind = other.OfferKind;
    MissionClass = other.MissionClass;
    Title = other.Title;
    Description = other.Description;
    Briefing = other.Briefing;
    IconTextureID = other.IconTextureID;
    return *this;
}

// .text:0631a970
void MissionVendorProperties::Clear()
{
    Key = -1;
    BaseID = 0;
    OfferID = 0;
    OfferKind = 0;
    MissionClass = 0;
    DestroyAndZero(Title);
    DestroyAndZero(Description);
    DestroyAndZero(Briefing);
    IconTextureID = 0;
}

// .text:0631a9d0. clear() releases the texts again, a no-op on an empty chain.
void MissionVendorProperties::Destroy()
{
    Title.Destroy();
    Description.Destroy();
    Briefing.Destroy();
    Clear();
}

unsigned long MissionVendorProperties::GetKey() const
{
    return (unsigned long)Key;
}

// .text:0631add0
char const* MissionVendorProperties::GetIconTexture() const
{
    switch (MissionClass)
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
    Key = -1;
    BaseID = desc.BaseID;
    OfferID = desc.OfferID;
    OfferKind = desc.OfferKind;
    MissionClass = desc.MissionClass;
    Title = desc.Title;
    Description = desc.Description;
    Briefing = desc.Briefing;
    IconTextureID = desc.IconTextureID;
}

// .text:0631aa50
void MissionVendorProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, 4);
    buf->PutVoid(&BaseID, 4);
    buf->PutVoid(&OfferID, 4);
    buf->PutVoid(&OfferKind, 4);
    buf->PutVoid(&MissionClass, 4);
    buf->PutFmtStr(Title);
    buf->PutFmtStr(Description);
    buf->PutFmtStr(Briefing);
    buf->PutVoid(&IconTextureID, 4);
}

// .text:0631ab00. Every dword before the texts goes through retail's own parameter stack cell
// (initially the MarshalBuffer pointer), so when get_void has too few bytes left the field
// receives the cell's previous content. IconTextureId goes through a never-initialised cell;
// the port starts that one at 0 (differs from retail only on a truncated buffer).
void MissionVendorProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, 4);
    Key = (int)scratch;
    buf->GetVoid(&scratch, 4);
    BaseID = scratch;
    buf->GetVoid(&scratch, 4);
    OfferID = scratch;
    buf->GetVoid(&scratch, 4);
    OfferKind = scratch;
    buf->GetVoid(&scratch, 4);
    MissionClass = scratch;
    Title = buf->GetFmtStr();
    Description = buf->GetFmtStr();
    Briefing = buf->GetFmtStr();
    unsigned int trailingScratch = 0;
    buf->GetVoid(&trailingScratch, 4);
    IconTextureID = trailingScratch;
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
    : Key(other.Key)
    , TargetID(other.TargetID)
    , Accepted(other.Accepted)
    , Reason(other.Reason)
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
    Key = other.Key;
    TargetID = other.TargetID;
    Accepted = other.Accepted;
    Reason = other.Reason;
    return *this;
}

// .text:0631af30
void MissionVendorAcceptanceInfo::Clear()
{
    Key = -1;
    TargetID = 0;
    Accepted = false;
    DestroyAndZero(Reason);
}

// .text:0631af60
void MissionVendorAcceptanceInfo::Destroy()
{
    Reason.Destroy();
    Clear();
}

// .text:0631af90
void MissionVendorAcceptanceInfo::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, 4);
    buf->PutVoid(&TargetID, 4);
    buf->PutBool(Accepted);
    buf->PutFmtStr(Reason);
}

// .text:0631afe0. The same stack-cell quirk as MissionVendorProperties::unmarshal.
void MissionVendorAcceptanceInfo::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, 4);
    Key = (int)scratch;
    buf->GetVoid(&scratch, 4);
    TargetID = scratch;
    Accepted = buf->GetBool();
    Reason = buf->GetFmtStr();
}

// 0x06261d90
unsigned long MissionVendorAcceptanceInfo::GetKey() const
{
    return (unsigned long)Key;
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
    : Key(other.Key)
    , BaseID(other.BaseID)
    , Breaking(other.Breaking)
    , Autoselect(other.Autoselect)
    , Icon(other.Icon)
    , CategoryName(other.CategoryName)
    , Headline(other.Headline)
    , Text(other.Text)
    , m_LogoTexture(other.m_LogoTexture)
    , AudioID(other.AudioID)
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
    Key = other.Key;
    BaseID = other.BaseID;
    Breaking = other.Breaking;
    Autoselect = other.Autoselect;
    Icon = other.Icon;
    CategoryName = other.CategoryName;
    Headline = other.Headline;
    Text = other.Text;
    MallocStrcpy(&m_LogoTexture, other.m_LogoTexture);
    AudioID = other.AudioID;
    return *this;
}

// .text:0631b300. The texts are released and zeroed; LogoTexture is only set to null (not
// freed), so clear() on a record that still owns one leaks it, as in retail.
void NewsBroadcastProperties::Clear()
{
    Key = -1;
    BaseID = 0;
    Breaking = false;
    Autoselect = false;
    Icon = 0;
    DestroyAndZero(CategoryName);
    DestroyAndZero(Headline);
    DestroyAndZero(Text);
    m_LogoTexture = nullptr;
    AudioID = 0;
}

// .text:0631b360
void NewsBroadcastProperties::Destroy()
{
    CategoryName.Destroy();
    Headline.Destroy();
    Text.Destroy();
    MallocStrfree(&m_LogoTexture);
    Clear();
}

unsigned long NewsBroadcastProperties::GetKey() const
{
    return (unsigned long)Key;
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
    Key = -1;
    BaseID = desc.BaseID;
    Breaking = desc.Breaking;
    Autoselect = desc.Autoselect;
    Icon = desc.Icon;
    CategoryName = desc.CategoryName;
    Headline = desc.Headline;
    Text = desc.Text;
    MallocStrcpy(&m_LogoTexture, desc.LogoTexture);
    AudioID = CreateID(desc.AudioName);
}

// .text:0631b3f0
void NewsBroadcastProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, 4);
    buf->PutVoid(&BaseID, 4);
    buf->PutBool(Breaking);
    buf->PutBool(Autoselect);
    buf->PutVoid(&Icon, 4);
    buf->PutFmtStr(CategoryName);
    buf->PutFmtStr(Headline);
    buf->PutFmtStr(Text);
    buf->PutString(m_LogoTexture);
    buf->PutFLID(AudioID);
}

// .text:0631b490. The same stack-cell quirk as MissionVendorProperties::unmarshal. LogoTexture
// is overwritten without freeing a previous string.
void NewsBroadcastProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, 4);
    Key = (int)scratch;
    buf->GetVoid(&scratch, 4);
    BaseID = scratch;
    Breaking = buf->GetBool();
    Autoselect = buf->GetBool();
    buf->GetVoid(&scratch, 4);
    Icon = scratch;
    CategoryName = buf->GetFmtStr();
    Headline = buf->GetFmtStr();
    Text = buf->GetFmtStr();
    m_LogoTexture = buf->GetString();
    AudioID = buf->GetFLID();
}

// ---------------------------------------------------------------------------
// CharacterProperties
// ---------------------------------------------------------------------------

// .text:0632d890. The inline Costume constructor zeroes the four part ids and the accessory
// count; retail leaves Cost.AccessoryIDs uninitialised, the port zeroes them too.
CharacterProperties::CharacterProperties()
    : Key(0)
    , SessionID(0)
    , RoomID(0)
    , NameIDs(0)
    , FactionID(0xffffffff)
    , m_NameWide(nullptr)
    , m_NameAnsi(nullptr)
    , CharType(0)
    , Posture(0)
    , m_Script(nullptr)
    , BehaviorID(0xffffffff)
    , VoiceID(0)
{
    memset(&Cost, 0, sizeof(Cost));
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
    Key = other.Key;
    SessionID = other.SessionID;
    RoomID = other.RoomID;
    NameIDs = other.NameIDs;
    FactionID = other.FactionID;
    MallocWstrcpy(&m_NameWide, other.m_NameWide);
    MallocStrcpy(&m_NameAnsi, other.m_NameAnsi);
    CharType = other.CharType;
    Posture = other.Posture;
    AssignCostume(Cost, other.Cost);
    MallocStrcpy(&m_Script, other.m_Script);
    BehaviorID = other.BehaviorID;
    VoiceID = other.VoiceID;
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
    return Key;
}

// .text:0632dc10. No destroy(): NameWide is set to null and the two strings are duplicated
// over the old pointers, so init() on a populated record leaks them, as in retail.
void CharacterProperties::Init(CharacterDescription const& desc)
{
    Key = 0;
    SessionID = 0;
    RoomID = desc.RoomID;
    NameIDs = desc.NameIDs;
    FactionID = desc.FactionID;
    m_NameWide = nullptr;
    MallocStrcpy(&m_NameAnsi, desc.Location);
    CharType = 0;
    Posture = 0;
    AssignCostume(Cost, desc.Cost);
    MallocStrcpy(&m_Script, desc.Script);
    BehaviorID = desc.BehaviorID;
    VoiceID = desc.VoiceID;
}

// .text:0632d910
void CharacterProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, 4);
    buf->PutVoid(&SessionID, 4);
    buf->PutVoid(&RoomID, 4);
    buf->PutVoid(&NameIDs, 4);
    buf->PutVoid(&FactionID, 4);
    buf->PutWstring(m_NameWide);
    buf->PutCostume(Cost);
    buf->PutString(m_Script);
    buf->PutVoid(&BehaviorID, 4);
    buf->PutString(m_NameAnsi);
    buf->PutVoid(&CharType, 4);
    buf->PutVoid(&Posture, 4);
    buf->PutVoid(&VoiceID, 4);
}

// .text:0632da10. The same stack-cell quirk as MissionVendorProperties::unmarshal. The strings
// are overwritten without freeing previous ones.
void CharacterProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, 4);
    Key = scratch;
    buf->GetVoid(&scratch, 4);
    SessionID = scratch;
    buf->GetVoid(&scratch, 4);
    RoomID = scratch;
    buf->GetVoid(&scratch, 4);
    NameIDs = scratch;
    buf->GetVoid(&scratch, 4);
    FactionID = scratch;
    m_NameWide = buf->GetWstring();
    AssignCostume(Cost, buf->GetCostume());
    m_Script = buf->GetString();
    buf->GetVoid(&scratch, 4);
    BehaviorID = scratch;
    m_NameAnsi = buf->GetString();
    buf->GetVoid(&scratch, 4);
    CharType = scratch;
    buf->GetVoid(&scratch, 4);
    Posture = scratch;
    buf->GetVoid(&scratch, 4);
    VoiceID = scratch;
}

// ---------------------------------------------------------------------------
// AmbientScriptInfo
// ---------------------------------------------------------------------------

// 0x06274130
AmbientScriptInfo::AmbientScriptInfo()
    : Type(0)
    , Path(nullptr)
    , Priority(0)
{
}

// 0x06274140 (shared with destroy): nothing but Path is touched.
AmbientScriptInfo::~AmbientScriptInfo()
{
    MallocStrfree(&Path);
}

// 0x062ee230: the string pointer is dropped, not freed.
void AmbientScriptInfo::Clear()
{
    Type = 0;
    Path = nullptr;
    Priority = 0;
}

// 0x06274140, the dtor's body.
void AmbientScriptInfo::Destroy()
{
    MallocStrfree(&Path);
}

// ---------------------------------------------------------------------------
// AmbientScriptProperties
// ---------------------------------------------------------------------------

// .text:0631b7a0
AmbientScriptProperties::AmbientScriptProperties()
    : Key(-1)
    , RoomID(0)
    , ScriptID(0)
    , Flag(true)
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
    Key = -1;
    RoomID = 0;
    ScriptID = 0;
    Flag = true;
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
    return (unsigned long)Key;
}

// .text:0631b8e0. With no self test, self-assignment frees Name before reading Other.Name,
// which is then null.
AmbientScriptProperties& AmbientScriptProperties::operator=(AmbientScriptProperties const& other)
{
    Destroy();
    Key = other.Key;
    RoomID = other.RoomID;
    ScriptID = other.ScriptID;
    Flag = other.Flag;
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
    RoomID = 0;
    ScriptID = 0;
    Key = 0;
    Flag = true;
    RoomID = desc.RoomID;
    ScriptID = desc.ScriptID;
    Flag = (unsigned char)desc.Flags != 0;
    MallocStrcpy(&m_Name, desc.Name);
}

// .text:0631b810
void AmbientScriptProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, 4);
    buf->PutVoid(&RoomID, 4);
    buf->PutVoid(&ScriptID, 4);
    buf->PutBool(Flag);
    buf->PutString(m_Name);
}

// .text:0631b880. The same stack-cell quirk as MissionVendorProperties::unmarshal. Name is
// overwritten without freeing a previous string.
void AmbientScriptProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, 4);
    Key = (int)scratch;
    buf->GetVoid(&scratch, 4);
    RoomID = scratch;
    buf->GetVoid(&scratch, 4);
    ScriptID = scratch;
    Flag = buf->GetBool();
    m_Name = buf->GetString();
}

// ---------------------------------------------------------------------------
// CostumeHint / BaseHint
// ---------------------------------------------------------------------------

// .text:06311370. Retail leaves Cost.AccessoryIDs uninitialised; the port zeroes them.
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
    m_Cost.PartIDs[0] = source.PartIDs[0];
    m_Cost.PartIDs[1] = source.PartIDs[1];
    m_Cost.PartIDs[2] = source.PartIDs[2];
    m_Cost.PartIDs[3] = source.PartIDs[3];
    m_Cost.AccessoryCount = source.AccessoryCount;
    for (int index = 0; index < (int)source.AccessoryCount; ++index)
        m_Cost.AccessoryIDs[index] = source.AccessoryIDs[index];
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
