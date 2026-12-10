// The base-side records: the mission vendor, news broadcast, character and ambient script
// properties and their descriptions, AmbientScriptInfo, CBaseHint, CCostumeHint and CBase.
//
// Network-serializable property bags, using FmtStr (FmtStr.h). Implemented in
// Bases/BaseProperties.cpp.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "Reputation.h"
#include "MarshalBuffer.h"

#include <cstddef>
#include <vector>

struct CObject;

// ---------------------------------------------------------------------------
// MissionVendorProperties / NewsBroadcastProperties / CharacterProperties
// Network-serializable property bags. Use FmtStr (FmtStr.h).
// ---------------------------------------------------------------------------

// The mission class of a vendor offer (MissionVendorOfferDescription / MissionVendorProperties::
// MissionClass), named as the icon textures GetIconTexture maps it to; any other value has no
// icon.
enum MissionClass
{
    MISSION_CLASS_DESTROY = 1,
    MISSION_CLASS_DESTROY_INSTALLATION = 2,
    MISSION_CLASS_ASSASSINATE = 3,
    MISSION_CLASS_DESTROY_CONTRABAND = 4,
    MISSION_CLASS_BOUNTY_OFFER = 5,
    MISSION_CLASS_RETRIEVE_MISSING_ITEM = 6,
};
// Property bag description structs
struct MissionVendorOfferDescription
{
    // FmtStr::Destroy on the three texts, then the members' own ~FmtStr.
    ~MissionVendorOfferDescription()
    {
        Title.Destroy();
        Description.Destroy();
        Briefing.Destroy();
    }

    // MissionVendorProperties::Init copies it to BaseID, which Server.dll's
    // BaseDB::CreateMissionVendor looks up in the base map.
    unsigned BaseID;
    // The offer id and kind (2 = vendor offer) the client sends back in
    // IServer::MissionResponse (ScriptSequence.cpp) and Content reads as the offerID and kind
    // of the MISSION_RESPONSE message (pub::Controller::MissionResponseMessage).
    unsigned OfferID;
    unsigned OfferKind;
    unsigned MissionClass;
    FmtStr Title;
    FmtStr Description;
    FmtStr Briefing;
    unsigned Reward;
    // pub::GF::MissionVendorOfferCreate hands it to BaseDB as the record's session filter
    // (0 = every session). MissionVendorProperties::Init does not read it.
    unsigned Filter;

    // Run after the three FmtStr default constructors: every field zero, each FmtStr destroyed
    // and zeroed (Content's MissionVendorOffers.cpp).
    void Init();
};

// NewsBroadcastDescription::Icon / NewsBroadcastProperties::Icon, named as the news.ini "icon"
// keywords; the client indexes its news icon tables with it.
enum NewsIcon : unsigned
{
    NEWS_ICON_DEFAULT = 0,      // Init's value, also kept for an unknown keyword
    NEWS_ICON_CRITICAL = 1,
    NEWS_ICON_WORLD = 2,
    NEWS_ICON_MISSION = 3,
    NEWS_ICON_SYSTEM = 4,
    NEWS_ICON_FACTION = 5,
    NEWS_ICON_UNIVERSE = 6,
};

struct NewsBroadcastDescription
{
    // NewsBroadcastProperties::Init copies it to BaseID, the key BaseDB::CreateNewsBroadcast
    // looks up in the base map.
    unsigned BaseID;
    // The rest from news.ini [NewsItem] keys.
    bool Breaking;          // "breaking"
    bool Autoselect;        // "autoselect"
    unsigned Icon;           // "icon", NewsIcon
    FmtStr CategoryName;     // "category"
    FmtStr Headline;         // "headline"
    FmtStr Text;             // "text"
    char const* LogoTexture; // "logo"
    char const* AudioName;   // "audio"
    // pub::GF::NewsBroadcastCreate's session filter; NewsBroadcastProperties::Init does not
    // read it.
    unsigned Filter;

    // Run after the three FmtStr default constructors: every field zero, each FmtStr destroyed
    // and zeroed (Content's BaseSupport.cpp).
    void Init();
};

struct CharacterDescription
{
    // A room/location id, not a system id: CharacterProperties::Init copies it to RoomID, and
    // Server.dll keys BaseDB's location tree by it.
    unsigned RoomID;
    Costume Cost;
    // CharacterProperties::Init copies NameIDs, BehaviorID and VoiceID to the fields of the
    // same names. Content's BarCharacter::Create stores the individual name into NameIDs, -1
    // into BehaviorID and the voice into VoiceID.
    unsigned NameIDs;
    unsigned FactionID;
    char const* Script;
    unsigned BehaviorID;
    char const* Location;
    unsigned VoiceID;
    // pub::GF::CharacterCreate stores it as the new node's session filter, which BaseDB tests
    // before every per-session dispatch, 0 meaning every session. CharacterProperties::Init
    // does not read it.
    unsigned Filter;
};

class COMMON_API MissionVendorProperties
{
public:
    MissionVendorProperties();
    MissionVendorProperties(MissionVendorProperties const& other);
    ~MissionVendorProperties();
    MissionVendorProperties& operator=(MissionVendorProperties const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    void Init(MissionVendorOfferDescription const& desc);  // retail: init
    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal
    // retail: get_key
    unsigned long GetKey() const;
    char const* GetIconTexture() const;  // retail: get_icon_texture

    // Server.dll's BaseDB stamps the handle into Key and keys the offer by BaseID.
    int Key;                    // default -1
    unsigned BaseID;
    unsigned OfferID;
    unsigned OfferKind;
    unsigned MissionClass;      // MissionClass
    FmtStr Title;
    FmtStr Description;
    FmtStr Briefing;
    // freelancer.exe's mission vendor shows it as the reward in credits (nonzero: FmtStr
    // string 0x732 with AppendInt(value); zero: string 0x741).
    unsigned Reward;
};

// Carries a client's accept/decline response (with an optional FmtStr reason) to a mission
// vendor offer. Not to be confused with the unrelated free function
// pub::GF::MissionVendorAcceptance (PubGF.cpp), which sends this same data
// (handle/accepted/reason/session) over the wire but does not use this class's marshal
// format directly.
class COMMON_API MissionVendorAcceptanceInfo  // retail: MissionVendorAcceptance
{
public:
    MissionVendorAcceptanceInfo();
    MissionVendorAcceptanceInfo(MissionVendorAcceptanceInfo const& other);
    ~MissionVendorAcceptanceInfo();
    MissionVendorAcceptanceInfo& operator=(MissionVendorAcceptanceInfo const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal
    unsigned long GetKey() const;  // retail: get_key

    // Server.dll fills a local one field by field before marshalling it.
    int Key;              // default -1
    unsigned TargetID;
    bool Accepted;
    FmtStr Reason;
};

class COMMON_API NewsBroadcastProperties
{
public:
    NewsBroadcastProperties();
    NewsBroadcastProperties(NewsBroadcastProperties const& other);
    ~NewsBroadcastProperties();
    NewsBroadcastProperties& operator=(NewsBroadcastProperties const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    void Init(NewsBroadcastDescription const& desc);  // retail: init
    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal
    // retail: get_key
    unsigned long GetKey() const;
    char const* GetLogoTexture() const;  // retail: get_logo_texture

    // Server.dll's BaseDB stamps Key and keys the broadcast by BaseID.
    int Key;                    // default -1
    unsigned BaseID;
    bool Breaking;             // from NewsBroadcastDescription::Breaking
    bool Autoselect;           // from NewsBroadcastDescription::Autoselect
    unsigned Icon;              // from NewsBroadcastDescription::Icon
    FmtStr CategoryName;
    FmtStr Headline;            // the list entry and the story title (freelancer NNNews.cpp)
    FmtStr Text;                // the story text
    char* LogoTexture;          // heap-owned (MallocStrcpy/MallocStrfree); nullptr => fall back to "genericnews"
    unsigned AudioID;           // CreateID() of NewsBroadcastDescription::AudioName
};

class COMMON_API CharacterProperties
{
public:
    CharacterProperties();
    ~CharacterProperties();
    CharacterProperties& operator=(CharacterProperties const& other);

    void Destroy();  // retail: destroy
    void Init(CharacterDescription const& desc);  // retail: init
    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal
    // retail: get_key
    unsigned long GetKey() const;

    // Server.dll's BaseDB writes these directly: Key is the pool handle (GetKey()),
    // SessionID the owning player's session (matched by BaseDB::ExitLocation), RoomID the
    // room (BaseDB keys its location map by it) and BehaviorID the script-behaviour handle.
    unsigned Key;
    unsigned SessionID;
    unsigned RoomID;
    // Init fills NameIDs, FactionID and Script from CharacterDescription. freelancer.exe's
    // CCharacterObject reads NameIDs as the ids of the name it shows, FactionID as the faction
    // marked met on a click and Script as the idle script it plays.
    unsigned NameIDs;
    unsigned FactionID;
    wchar_t* NameWide;          // wide string
    // Server's BaseDB stores CharType 1 for a player and 0 for a placed character, with the
    // placement's posture; freelancer.exe's RoomControl matches both against the placement's
    // char type and posture, and CCharacterObject treats CharType 1 as the shared-deform
    // player. VoiceID is CreateID(voice) on the server and Content's voice on a bar character.
    char* NameAnsi;             // heap-owned (MallocStrcpy); the character-placement name
    unsigned CharType;
    unsigned Posture;
    Costume Cost;
    char* Script;               // heap-owned (MallocStrcpy); the idle script (Thorn file)
    unsigned BehaviorID;
    unsigned VoiceID;
};

// AmbientScriptDescription — input to pub::GF::AmbientScriptCreate (Server.dll). Lives here
// (not Pub.h) because it pairs with the other pub::GF property-bag classes below.
struct AmbientScriptDescription
{
    unsigned RoomID;      // BaseDB room/location key (BaseDB::FindLocation)
    unsigned ScriptID;
    unsigned Flags;       // only the low byte is read (AmbientScriptProperties::Init)
    char const* Name;
    // pub::GF::AmbientScriptCreate stores it as the new record's session filter, the value
    // BaseDB compares against each session id.
    unsigned Filter;
};

// Backs Server.dll's pub::GF::AmbientScriptCreate (see PubGF.cpp / BaseDB::CreateAmbientScript).
// Same small "network property bag" shape as MissionVendorProperties/NewsBroadcastProperties
// above, just simpler: no FmtStr members -- Name is a plain heap string copied from
// AmbientScriptDescription::Name.
class COMMON_API AmbientScriptProperties
{
public:
    AmbientScriptProperties();
    ~AmbientScriptProperties();
    AmbientScriptProperties& operator=(AmbientScriptProperties const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    void Init(AmbientScriptDescription const& desc);  // retail: init
    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal
    // retail: get_key
    unsigned long GetKey() const;

    // Key defaults to -1; Init() resets it to 0, as in the original. Server.dll's
    // RoomEntry::CreateAmbientScript then stores the allocated handle directly; there is no
    // setter.
    int Key;                // default -1; 0 right after Init(); handle id once registered
    unsigned RoomID;        // from AmbientScriptDescription::RoomID
    unsigned ScriptID;      // from AmbientScriptDescription::ScriptID
    bool SoundsUseFade;             // from AmbientScriptDescription::Flags (low byte); default true
    char* Name;             // heap-owned (MallocStrcpy/MallocStrfree)
};

// AmbientScriptInfo::Type: the kind of a room's "scene =" line (ambient | traffic | once).
enum AmbientScriptType
{
    AMBIENT_SCRIPT_AMBIENT = 1,
    AMBIENT_SCRIPT_TRAFFIC = 2,    // obsolete, ReadAmbientScript warns
    AMBIENT_SCRIPT_ONCE = 3,
};
// ---------------------------------------------------------------------------
// AmbientScriptInfo -- the record of a room's "scene =" line. RoomData keeps them behind
// pointers in AmbientScripts: ReadAmbientScript writes the type, copies the script path with
// MallocStrcpy and stores the priority id, and the destructor frees Path. freelancer.exe
// reads the three fields directly when a room scene starts. The original exports only the
// constructor, destructor, Clear and Destroy, and no other module imports them.
// ---------------------------------------------------------------------------
struct COMMON_API AmbientScriptInfo
{
    AmbientScriptInfo();
    ~AmbientScriptInfo();
    // The original exports no operator=, and nothing assigns an AmbientScriptInfo. Without
    // this the implicit copy assignment of a COMMON_API struct is exported. The implicit copy
    // constructor is not exported, so it is left as is.
    AmbientScriptInfo& operator=(AmbientScriptInfo const&) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    int Type;               // AmbientScriptType
    char* Path;             // the .thn script (MallocStrcpy; MallocStrfree in Destroy)
    unsigned Priority;      // CreateID(priority token), 0 without one; RtcSlider gate
};

// ---------------------------------------------------------------------------
// CCostumeHint / CBaseHint — serializable hint structs
// ---------------------------------------------------------------------------
// The base of the hint family: a kind tag and the Serialize / UnSerialize / CleanUp interface.
struct COMMON_API CBaseHint  // retail: BaseHint
{
    CBaseHint();
    CBaseHint(CBaseHint const& other);
    virtual ~CBaseHint();
    CBaseHint& operator=(CBaseHint const& other);

    virtual unsigned Serialize(unsigned char** outBuf) = 0;
    virtual void UnSerialize(unsigned char* buf, unsigned size) = 0;
    virtual void CleanUp(unsigned char* buf) = 0;

    unsigned GetKind() const { return m_Kind; }

protected:
    // The hint's kind. CCostumeHint's constructor sets it to 1 (CCostumeHint is the only known
    // subclass). The original's CBaseHint constructor leaves it unset; here it starts at zero.
    unsigned m_Kind;
};

struct COMMON_API CCostumeHint : public CBaseHint  // retail: CostumeHint
{
    CCostumeHint();
    CCostumeHint(CCostumeHint const& other);
    virtual ~CCostumeHint();
    CCostumeHint& operator=(CCostumeHint const& other);

    unsigned Serialize(unsigned char** outBuf) override;
    void UnSerialize(unsigned char* buf, unsigned size) override;
    void CleanUp(unsigned char* buf) override;

    Costume const& GetCost() const { return m_Cost; }
    // Copies the part ids, the accessory count and that many accessory ids from source.
    void AssignCost(Costume const& source);

private:
    // The hinted costume. The constructor zeroes it, the copy constructor copies it whole,
    // operator= is Costume's count-bounded copy, and Serialize / UnSerialize move exactly
    // sizeof(Costume) bytes. Content fills it from a dialog Costume.
    Costume m_Cost;
};

// ---------------------------------------------------------------------------
// CBase — lightweight base holding a CObject. IObjInspectImpl (IObjInspectImpl.h) embeds it
// inline with no room for anything past m_Object. Advise() and NotifyOfDestruction() do
// nothing.
struct COMMON_API CBase
{
    CBase();
    CBase(CBase const& other);
    virtual ~CBase();
    CBase& operator=(CBase const& other);

    void Advise(bool flag);  // retail: advise
    void Cobject(CObject* obj);  // retail: cobject
    CObject* Cobject() const;  // retail: cobject
    long GetIndex() const;  // retail: get_index
    void NotifyOfDestruction(void* ptr);  // retail: notify_of_destruction
    // Non-virtual read of m_Object for classes where IObjInspectImpl's virtual Cobject() hides
    // the one above.
    CObject* GetCObject() const { return m_Object; }

protected:
    CObject* m_Object;
};
