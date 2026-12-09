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

#include "Archetypes/GoodsInternal.h"
#include "Common/Object.h"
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

// Retail: 0x0631a770
MissionVendorProperties::MissionVendorProperties()
{
    Clear();
}

// Memberwise.
// Retail: 0x06308d10
MissionVendorProperties::MissionVendorProperties(MissionVendorProperties const& other)
    : Key(other.Key)
    , BaseID(other.BaseID)
    , OfferID(other.OfferID)
    , OfferKind(other.OfferKind)
    , MissionClass(other.MissionClass)
    , Title(other.Title)
    , Description(other.Description)
    , Briefing(other.Briefing)
    , Reward(other.Reward)
{
}

// Retail: 0x0631a890
MissionVendorProperties::~MissionVendorProperties()
{
    Destroy();
}

// No self test.
// Retail: 0x0631ac40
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
    Reward = other.Reward;
    return *this;
}

// Retail: 0x0631a970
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
    Reward = 0;
}

// clear() releases the texts again, a no-op on an empty chain.
// Retail: 0x0631a9d0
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

// Retail: 0x0631add0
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

// Retail: 0x0631ad10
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
    Reward = desc.Reward;
}

// Retail: 0x0631aa50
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
    buf->PutVoid(&Reward, 4);
}

// Every dword before the texts goes through retail's own parameter stack cell
// (initially the MarshalBuffer pointer), so when get_void has too few bytes left the field
// receives the cell's previous content. IconTextureId goes through a never-initialised cell;
// the port starts that one at 0 (differs from retail only on a truncated buffer).
// Retail: 0x0631ab00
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
    Reward = trailingScratch;
}

// ---------------------------------------------------------------------------
// MissionVendorAcceptance
// ---------------------------------------------------------------------------

// Retail: 0x0631ae20
MissionVendorAcceptanceInfo::MissionVendorAcceptanceInfo()
{
    Clear();
}

// Memberwise.
// Retail: 0x06308da0
MissionVendorAcceptanceInfo::MissionVendorAcceptanceInfo(MissionVendorAcceptanceInfo const& other)
    : Key(other.Key)
    , TargetID(other.TargetID)
    , Accepted(other.Accepted)
    , Reason(other.Reason)
{
}

// Retail: 0x0631aeb0
MissionVendorAcceptanceInfo::~MissionVendorAcceptanceInfo()
{
    Destroy();
}

// No self test.
// Retail: 0x0631b080
MissionVendorAcceptanceInfo& MissionVendorAcceptanceInfo::operator=(MissionVendorAcceptanceInfo const& other)
{
    Destroy();
    Key = other.Key;
    TargetID = other.TargetID;
    Accepted = other.Accepted;
    Reason = other.Reason;
    return *this;
}

// Retail: 0x0631af30
void MissionVendorAcceptanceInfo::Clear()
{
    Key = -1;
    TargetID = 0;
    Accepted = false;
    DestroyAndZero(Reason);
}

// Retail: 0x0631af60
void MissionVendorAcceptanceInfo::Destroy()
{
    Reason.Destroy();
    Clear();
}

// Retail: 0x0631af90
void MissionVendorAcceptanceInfo::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, 4);
    buf->PutVoid(&TargetID, 4);
    buf->PutBool(Accepted);
    buf->PutFmtStr(Reason);
}

// The same stack-cell quirk as MissionVendorProperties::unmarshal.
// Retail: 0x0631afe0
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

// Retail: 0x06261d90
unsigned long MissionVendorAcceptanceInfo::GetKey() const
{
    return (unsigned long)Key;
}

// ---------------------------------------------------------------------------
// NewsBroadcastProperties
// ---------------------------------------------------------------------------

// Retail: 0x0631b0e0
NewsBroadcastProperties::NewsBroadcastProperties()
{
    Clear();
}

// The compiler's memberwise copy -- LogoTexture is copied as a POINTER, not
// duplicated, although destroy() frees it: destroying both the copy and the original frees the
// string twice, as in retail. No retail module calls this constructor.
// Retail: 0x06308dd0
NewsBroadcastProperties::NewsBroadcastProperties(NewsBroadcastProperties const& other)
    : Key(other.Key)
    , BaseID(other.BaseID)
    , Breaking(other.Breaking)
    , Autoselect(other.Autoselect)
    , Icon(other.Icon)
    , CategoryName(other.CategoryName)
    , Headline(other.Headline)
    , Text(other.Text)
    , LogoTexture(other.LogoTexture)
    , AudioID(other.AudioID)
{
}

// Retail: 0x0631b210
NewsBroadcastProperties::~NewsBroadcastProperties()
{
    Destroy();
}

// LogoTexture is duplicated here (unlike the copy ctor); no self test.
// Retail: 0x0631b5c0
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
    MallocStrcpy(&LogoTexture, other.LogoTexture);
    AudioID = other.AudioID;
    return *this;
}

// The texts are released and zeroed; LogoTexture is only set to null (not
// freed), so clear() on a record that still owns one leaks it, as in retail.
// Retail: 0x0631b300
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
    LogoTexture = nullptr;
    AudioID = 0;
}

// Retail: 0x0631b360
void NewsBroadcastProperties::Destroy()
{
    CategoryName.Destroy();
    Headline.Destroy();
    Text.Destroy();
    MallocStrfree(&LogoTexture);
    Clear();
}

unsigned long NewsBroadcastProperties::GetKey() const
{
    return (unsigned long)Key;
}

// Retail: 0x0631b790
char const* NewsBroadcastProperties::GetLogoTexture() const
{
    return (LogoTexture != nullptr) ? LogoTexture : "genericnews";
}

// No test of audioName (CreateID maps null to 0).
// Retail: 0x0631b6a0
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
    MallocStrcpy(&LogoTexture, desc.LogoTexture);
    AudioID = CreateID(desc.AudioName);
}

// Retail: 0x0631b3f0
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
    buf->PutString(LogoTexture);
    buf->PutFLID(AudioID);
}

// The same stack-cell quirk as MissionVendorProperties::unmarshal. LogoTexture
// is overwritten without freeing a previous string.
// Retail: 0x0631b490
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
    LogoTexture = buf->GetString();
    AudioID = buf->GetFLID();
}

// ---------------------------------------------------------------------------
// CharacterProperties
// ---------------------------------------------------------------------------

// The inline Costume constructor zeroes the four part ids and the accessory
// count; retail leaves Cost.AccessoryIDs uninitialised, the port zeroes them too.
// Retail: 0x0632d890
CharacterProperties::CharacterProperties()
    : Key(0)
    , SessionID(0)
    , RoomID(0)
    , NameIDs(0)
    , FactionID(0xffffffff)
    , NameWide(nullptr)
    , NameAnsi(nullptr)
    , CharType(0)
    , Posture(0)
    , Script(nullptr)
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

// No self test and no destroy(): the strings are duplicated over the old
// pointers without freeing them (malloc_strcpy never frees), and the Costume goes through its
// inline operator= (the count-bounded copy).
// Retail: 0x0632db50
CharacterProperties& CharacterProperties::operator=(CharacterProperties const& other)
{
    Key = other.Key;
    SessionID = other.SessionID;
    RoomID = other.RoomID;
    NameIDs = other.NameIDs;
    FactionID = other.FactionID;
    MallocWstrcpy(&NameWide, other.NameWide);
    MallocStrcpy(&NameAnsi, other.NameAnsi);
    CharType = other.CharType;
    Posture = other.Posture;
    AssignCostume(Cost, other.Cost);
    MallocStrcpy(&Script, other.Script);
    BehaviorID = other.BehaviorID;
    VoiceID = other.VoiceID;
    return *this;
}

// 0632d8d0 (ICF-shared with ~CharacterProperties). Frees +0x14 (malloc_wstrfree is the same VA
// as malloc_strfree), +0x18 and +0x58; no other field is touched.
void CharacterProperties::Destroy()
{
    MallocWstrfree(&NameWide);
    MallocStrfree(&NameAnsi);
    MallocStrfree(&Script);
    NameWide = nullptr;
    Script = nullptr;
    NameAnsi = nullptr;
}

unsigned long CharacterProperties::GetKey() const
{
    return Key;
}

// No destroy(): NameWide is set to null and the two strings are duplicated
// over the old pointers, so init() on a populated record leaks them, as in retail.
// Retail: 0x0632dc10
void CharacterProperties::Init(CharacterDescription const& desc)
{
    Key = 0;
    SessionID = 0;
    RoomID = desc.RoomID;
    NameIDs = desc.NameIDs;
    FactionID = desc.FactionID;
    NameWide = nullptr;
    MallocStrcpy(&NameAnsi, desc.Location);
    CharType = 0;
    Posture = 0;
    AssignCostume(Cost, desc.Cost);
    MallocStrcpy(&Script, desc.Script);
    BehaviorID = desc.BehaviorID;
    VoiceID = desc.VoiceID;
}

// Retail: 0x0632d910
void CharacterProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, 4);
    buf->PutVoid(&SessionID, 4);
    buf->PutVoid(&RoomID, 4);
    buf->PutVoid(&NameIDs, 4);
    buf->PutVoid(&FactionID, 4);
    buf->PutWstring(NameWide);
    buf->PutCostume(Cost);
    buf->PutString(Script);
    buf->PutVoid(&BehaviorID, 4);
    buf->PutString(NameAnsi);
    buf->PutVoid(&CharType, 4);
    buf->PutVoid(&Posture, 4);
    buf->PutVoid(&VoiceID, 4);
}

// The same stack-cell quirk as MissionVendorProperties::unmarshal. The strings
// are overwritten without freeing previous ones.
// Retail: 0x0632da10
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
    NameWide = buf->GetWstring();
    AssignCostume(Cost, buf->GetCostume());
    Script = buf->GetString();
    buf->GetVoid(&scratch, 4);
    BehaviorID = scratch;
    NameAnsi = buf->GetString();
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

// Retail: 0x06274130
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

// The string pointer is dropped, not freed.
// Retail: 0x062ee230
void AmbientScriptInfo::Clear()
{
    Type = 0;
    Path = nullptr;
    Priority = 0;
}

// The dtor's body.
// Retail: 0x06274140
void AmbientScriptInfo::Destroy()
{
    MallocStrfree(&Path);
}

// ---------------------------------------------------------------------------
// AmbientScriptProperties
// ---------------------------------------------------------------------------

// Retail: 0x0631b7a0
AmbientScriptProperties::AmbientScriptProperties()
    : Key(-1)
    , RoomID(0)
    , ScriptID(0)
    , SoundsUseFade(true)
    , Name(nullptr)
{
}

// .text:0631b7c0 (one body with destroy()).
AmbientScriptProperties::~AmbientScriptProperties()
{
    Destroy();
}

// Name is set to null, not freed.
// Retail: 0x0631b7f0
void AmbientScriptProperties::Clear()
{
    Key = -1;
    RoomID = 0;
    ScriptID = 0;
    SoundsUseFade = true;
    Name = nullptr;
}

// Retail: 0x0631b7c0
void AmbientScriptProperties::Destroy()
{
    MallocStrfree(&Name);
    Clear();
}

// 0x06261d90 (ICF-folded with BaseData::get_base_id and other first-dword getters).
unsigned long AmbientScriptProperties::GetKey() const
{
    return (unsigned long)Key;
}

// With no self test, self-assignment frees Name before reading Other.Name,
// which is then null.
// Retail: 0x0631b8e0
AmbientScriptProperties& AmbientScriptProperties::operator=(AmbientScriptProperties const& other)
{
    Destroy();
    Key = other.Key;
    RoomID = other.RoomID;
    ScriptID = other.ScriptID;
    SoundsUseFade = other.SoundsUseFade;
    MallocStrcpy(&Name, other.Name);
    return *this;
}

// .text:0631b930. Key becomes 0 here (clear() makes it -1); Server's
// RoomEntry::CreateAmbientScript (FUN_06d12520) stores the real handle afterwards. The
// flag is the low byte of Desc.Flags; the port's bool normalises a byte other than 0/1 to 1
// -- every producer (Content's ambient-scene actions) passes 0.
void AmbientScriptProperties::Init(AmbientScriptDescription const& desc)
{
    MallocStrfree(&Name);
    RoomID = 0;
    ScriptID = 0;
    Key = 0;
    SoundsUseFade = true;
    RoomID = desc.RoomID;
    ScriptID = desc.ScriptID;
    SoundsUseFade = (unsigned char)desc.Flags != 0;
    MallocStrcpy(&Name, desc.Name);
}

// Retail: 0x0631b810
void AmbientScriptProperties::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&Key, 4);
    buf->PutVoid(&RoomID, 4);
    buf->PutVoid(&ScriptID, 4);
    buf->PutBool(SoundsUseFade);
    buf->PutString(Name);
}

// The same stack-cell quirk as MissionVendorProperties::unmarshal. Name is
// overwritten without freeing a previous string.
// Retail: 0x0631b880
void AmbientScriptProperties::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)(std::uintptr_t)buf;
    buf->GetVoid(&scratch, 4);
    Key = (int)scratch;
    buf->GetVoid(&scratch, 4);
    RoomID = scratch;
    buf->GetVoid(&scratch, 4);
    ScriptID = scratch;
    SoundsUseFade = buf->GetBool();
    Name = buf->GetString();
}

// ---------------------------------------------------------------------------
// CostumeHint / BaseHint
// ---------------------------------------------------------------------------

// Retail leaves Cost.AccessoryIDs uninitialised; the port zeroes them.
// Retail: 0x06311370
CCostumeHint::CCostumeHint()
{
    memset(&m_Cost, 0, sizeof(m_Cost));
    m_Kind = 1;
}

// All thirteen Costume dwords are copied (not count-bounded).
// Retail: 0x06311280
CCostumeHint::CCostumeHint(CCostumeHint const& other)
    : CBaseHint(other)
    , m_Cost(other.m_Cost)
{
}

CCostumeHint::~CCostumeHint()
{
}

// The Costume's count-bounded operator=. No self test, no bound on the count.
// Retail: 0x063112b0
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

// Neither pointer is tested. CleanUp frees the block.
// Retail: 0x063113a0
unsigned CCostumeHint::Serialize(unsigned char** outBuf)
{
    unsigned char* buf = new unsigned char[sizeof(Costume)];
    memcpy(buf, &m_Cost, sizeof(Costume));
    *outBuf = buf;
    return sizeof(Costume);
}

// No test of Buf or of Size: Size above 0x34 runs past the Costume, as in retail.
// Retail: 0x063113d0
void CCostumeHint::UnSerialize(unsigned char* buf, unsigned size)
{
    memcpy(&m_Cost, buf, size);
}

// Retail: 0x06311400
void CCostumeHint::CleanUp(unsigned char* buf)
{
    if (buf != nullptr)
        delete[] buf;
}

// Retail leaves Kind uninitialised; the port zeroes it.
// Retail: 0x063111e0
CBaseHint::CBaseHint()
    : m_Kind(0)
{
}

// Retail: 0x063111f0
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

// Retail: 0x062a8250
CBase::CBase()
    : m_Object(nullptr)
{
}

// Retail: 0x062a8260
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
