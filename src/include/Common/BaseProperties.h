// The base-side records: the mission vendor, news broadcast, character and ambient script
// properties and their descriptions, AmbientScriptInfo, BaseHint, CostumeHint and CBase.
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
// MissionClass), named as the icon textures get_icon_texture maps it to; any other value has no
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
    // Content.dll FUN_06f04b10 (06f04b10-06f04b89, thiscall; the end of each loop pass of
    // FUN_06f047e0 at 06f049cf and its EH state 5 funclet 06faccc2): FmtStr::destroy on +0x10,
    // +0x28, +0x40, then the members' ~FmtStr (+0x40, +0x28, +0x10).
    ~MissionVendorOfferDescription()
    {
        title.Destroy();
        description.Destroy();
        briefing.Destroy();
    }

    // +0x00. init() copies it to MissionVendorProperties+0x04, which Server.dll's BaseDB::CreateMissionVendor
    // (FUN_06d14dc0, .text:06d14dcb `MOV EAX,[EDI+0x4]`) looks up in the BASE map.
    unsigned baseID;
    // +0x04 / +0x08: the offer id and kind (2 = vendor offer) the client sends back in
    // IServer::MissionResponse (ScriptSequence.cpp) and Content reads as the offerID and kind
    // of the MISSION_RESPONSE message (pub::Controller::MissionResponseMessage).
    unsigned offerID;
    unsigned offerKind;
    unsigned missionClass;
    FmtStr title;
    FmtStr description;
    FmtStr briefing;
    unsigned iconTextureID;
    // +0x5c. pub::GF::MissionVendorOfferCreate reads it (.text:06d1834a
    // `MOV EAX,[ESI+0x5c]`) and hands it to BaseDB as the record's session
    // filter (0 = every session). init() does not touch it.
    unsigned filter;

    // Content.dll FUN_06f04ab0, run after the three FmtStr default constructors: every field
    // zero, each FmtStr destroyed and its 0x18 bytes zeroed (Content's MissionVendorOffers.cpp).
    void Init();
};

// NewsBroadcastDescription::icon / NewsBroadcastProperties::m_Icon, named as the news.ini "icon"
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
    // +0x00. init() copies it to NewsBroadcastProperties+0x04, the key BaseDB::CreateNewsBroadcast
    // (FUN_06d15140, .text:06d1514b) looks up in the BASE map.
    unsigned baseID;
    // The rest from news.ini [NewsItem] keys (content FUN_06eb40c0).
    bool breaking;          // +0x04 "breaking"
    bool autoselect;        // +0x05 "autoselect"
    unsigned icon;           // +0x08 "icon", NewsIcon
    FmtStr categoryName;     // +0x0C "category"
    FmtStr headline;         // +0x24 "headline"
    FmtStr text;             // +0x3C "text"
    char const* logoTexture; // +0x54 "logo"
    char const* audioName;   // +0x58 "audio"
    // +0x5c. pub::GF::NewsBroadcastCreate's session filter (.text:06d1846a
    // `MOV EAX,[ESI+0x5c]`); init() does not touch it.
    unsigned filter;

    // Content.dll FUN_06eb5f50, run after the three FmtStr default constructors: every field
    // zero, each FmtStr destroyed and its 0x18 bytes zeroed (Content's BaseSupport.cpp).
    void Init();
};

struct CharacterDescription
{
    // A room/location id, not a system id: CharacterProperties::init copies it to +0x08
    // (.text:0632dc20), and Server.dll's FUN_06d14870 (.text:06d1487b) keys BaseDB's
    // LOCATION tree (BaseDB+0x1c) by it.
    unsigned roomID;
    Costume cost;
    // +0x38 / +0x44 / +0x4c: init copies them to CharacterProperties' NameIds / BehaviorId /
    // VoiceId (.text:0632dc25, 0632dc95, 0632dc9e). Content's FBarCharacter::Create (06ea7d20)
    // stores the individual name into +0x38, -1 into +0x44 and the voice into +0x4c.
    unsigned nameIDs;
    unsigned factionID;
    char const* script;
    unsigned behaviorID;
    char const* location;
    unsigned voiceID;
    // +0x50. pub::GF::CharacterCreate reads it (.text:06d17f6a) and FUN_06d120b0 stores it as
    // the new node's session filter at node+0x04 (.text:06d12205); FUN_06d11b50 tests it
    // before every per-session dispatch, 0 meaning every session. init() never touches it.
    unsigned filter;
};

// Retail size 0x60.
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
    unsigned long GetKey() const;  // retail ?get_key@...@@QBEKXZ (K = unsigned long)
    char const* GetIconTexture() const;  // retail: get_icon_texture

public:
    void SetKey(int value) { m_Key = value; }
    unsigned GetBaseID() const { return m_BaseID; }
    unsigned GetOfferID() const { return m_OfferID; }
    unsigned GetOfferKind() const { return m_OfferKind; }
    unsigned GetMissionClass() const { return m_MissionClass; }
    const FmtStr& GetTitle() const { return m_Title; }
    const FmtStr& GetDescription() const { return m_Description; }
    const FmtStr& GetBriefing() const { return m_Briefing; }
    unsigned GetIconTextureID() const { return m_IconTextureID; }

private:
    // Server.dll's BaseDB stamps the handle into Key (FUN_06d13070 .text:06d131c3)
    // and keys the offer by BaseId.
    int m_Key;                    // +0x00  default -1
    unsigned m_BaseID;            // +0x04
    unsigned m_OfferID;           // +0x08
    unsigned m_OfferKind;         // +0x0C
    unsigned m_MissionClass;      // +0x10  1=destroy,2=destroyinstall,3=assassinate,...
    FmtStr m_Title;               // +0x14  sizeof 0x18 (6 DWORDs)
    FmtStr m_Description;         // +0x2C
    FmtStr m_Briefing;            // +0x44
    // +0x5C. The name is a guess nothing confirms: freelancer.exe's NN_MissionVendor reads it
    // as the reward in credits (0x0048ca94..0x0048cab7: nonzero -> FmtStr mad-lib 0x732 +
    // append_int(value), zero -> mad-lib 0x741). The icon comes from +0x10 instead.
    unsigned m_IconTextureID;
};

// 0x14 header + three FmtStr at 0x18 each = 0x5C, plus the icon id.

// Retail Common.dll class carrying a client's accept/decline response (with an optional
// FmtStr reason) to a mission vendor offer. Not to be confused with the
// unrelated free function pub::GF::MissionVendorAcceptance (PubGF.cpp), which sends
// this same data (handle/accepted/reason/session) over the wire but does not use this
// class's marshal format directly.
// Retail size 0x24.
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
    // 0x06261d90 ?get_key@MissionVendorAcceptance@@QBEKXZ: MOV EAX,[ECX] / RET (ICF-shared
    // with AmbientScriptProperties::get_key and other "return the first dword" getters).
    unsigned long GetKey() const;  // retail: get_key

public:
    void SetKey(int value) { m_Key = value; }
    void SetTargetID(unsigned value) { m_TargetID = value; }
    bool IsAccepted() const { return m_Accepted; }
    void SetAccepted(bool value) { m_Accepted = value; }
    const FmtStr& GetReason() const { return m_Reason; }
    void SetReason(const FmtStr& value) { m_Reason = value; }

private:
    // Server.dll's FUN_06d13270 fills a local one field by field (.text:06d1329f)
    // before marshalling it.
    int m_Key;              // +0x00  default -1
    unsigned m_TargetID;     // +0x04
    bool m_Accepted;        // +0x08
    FmtStr m_Reason;         // +0x0C  sizeof 0x18
};

// Retail size 0x60.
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
    unsigned long GetKey() const;  // retail ?get_key@...@@QBEKXZ (K = unsigned long)
    char const* GetLogoTexture() const;  // retail: get_logo_texture

public:
    void SetKey(int value) { m_Key = value; }
    unsigned GetBaseID() const { return m_BaseID; }
    bool IsBreaking() const { return m_Breaking; }
    bool IsAutoselect() const { return m_Autoselect; }
    unsigned GetIcon() const { return m_Icon; }
    const FmtStr& GetHeadline() const { return m_Headline; }
    const FmtStr& GetText() const { return m_Text; }

private:
    // Server.dll's BaseDB stamps Key (FUN_06d13350 .text:06d134a3) and keys the
    // broadcast by BaseId.
    int m_Key;                    // +0x00  default -1
    unsigned m_BaseID;            // +0x04
    bool m_Breaking;             // +0x08  from NewsBroadcastDescription::bBreaking
    bool m_Autoselect;           // +0x09  from NewsBroadcastDescription::bAutoselect (+2 bytes padding follows)
    unsigned m_Icon;              // +0x0C  from NewsBroadcastDescription::Icon
    FmtStr m_CategoryName;        // +0x10
    FmtStr m_Headline;            // +0x28  the list entry and the story title (freelancer NNNews.cpp)
    FmtStr m_Text;                // +0x40  the story text
    char* m_LogoTexture;          // +0x58  heap-owned (malloc_strcpy/malloc_strfree); nullptr => fall back to "genericnews"
    unsigned m_AudioID;           // +0x5C  CreateID() of NewsBroadcastDescription::audioName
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
    unsigned long GetKey() const;  // retail ?get_key@...@@QBEKXZ (K = unsigned long)

public:
    void SetKey(unsigned value) { m_Key = value; }
    unsigned GetSessionID() const { return m_SessionID; }
    void SetSessionID(unsigned value) { m_SessionID = value; }
    unsigned GetRoomID() const { return m_RoomID; }
    void SetRoomID(unsigned value) { m_RoomID = value; }
    unsigned GetNameIDs() const { return m_NameIDs; }
    void SetNameIDs(unsigned value) { m_NameIDs = value; }
    unsigned GetFactionID() const { return m_FactionID; }
    void SetFactionID(unsigned value) { m_FactionID = value; }
    wchar_t* GetNameWide() const { return m_NameWide; }
    char* GetNameAnsi() const { return m_NameAnsi; }
    void SetNameAnsi(char* value) { m_NameAnsi = value; }
    unsigned GetCharType() const { return m_CharType; }
    void SetCharType(unsigned value) { m_CharType = value; }
    unsigned GetPosture() const { return m_Posture; }
    void SetPosture(unsigned value) { m_Posture = value; }
    const Costume& GetCost() const { return m_Cost; }
    char* GetScript() const { return m_Script; }
    unsigned GetBehaviorID() const { return m_BehaviorID; }
    void SetBehaviorID(unsigned value) { m_BehaviorID = value; }
    unsigned GetVoiceID() const { return m_VoiceID; }
    void SetVoiceID(unsigned value) { m_VoiceID = value; }
    // For the functions that fill these members in place (MallocStrcpy, a costume lookup).
    wchar_t*& GetMutableNameWide() { return m_NameWide; }
    Costume& GetMutableCost() { return m_Cost; }
    char*& GetMutableScript() { return m_Script; }

private:
    // Server.dll's BaseDB writes these directly (FUN_06d11ee0 / FUN_06d120b0 /
    // FUN_06d14ac0).
    //   +0x00 the pool handle FUN_06d120b0 / FUN_06d11ee0 store (get_key()),
    //   +0x04 the owning player's session (FUN_06d11ee0 .text:06d11f51, matched
    //         by BaseDB::ExitLocation, FUN_06d143e0),
    //   +0x08 the room (FUN_06d14870 .text:06d1487b keys the LOCATION map by it),
    //   +0x5c the script-behaviour handle (FUN_06d14ac0 .text:06d14b5f).
    unsigned m_Key;               // +0x00
    unsigned m_SessionID;         // +0x04
    unsigned m_RoomID;            // +0x08
    // +0x0C / +0x10 / +0x58: init fills them from CharacterDescription's VoiceId / FactionId / Script, and freelancer.exe's
    // CharacterObject reads +0x0C as the ids of the name it shows (FUN_00444290 0x004447f6,
    // FUN_0041c770), +0x10 as the faction marked met on a click (FUN_00445c10 0x00445c32 and
    // FUN_00445720 0x004459ee), and +0x58 as the idle script it plays (0x00444812).
    unsigned m_NameIDs;           // +0x0C
    unsigned m_FactionID;         // +0x10
    wchar_t* m_NameWide;          // +0x14  wide string
    // +0x1c / +0x20 / +0x60: Server's BaseDB stores m_CharType 1 for a player (.text:06d1201a) and 0 for a placed character
    // (.text:06d121fb), with the placement's posture (.text:06d12202); freelancer.exe's
    // RoomControl matches both against the placement's char type and posture, and
    // CharacterObject treats m_CharType 1 as the shared-deform player. VoiceId is
    // CreateID(voice) on the server (.text:06d12005) and Content's voice on a bar character.
    char* m_NameAnsi;             // +0x18  heap-owned (malloc_strcpy); the character-placement name
    unsigned m_CharType;          // +0x1C
    unsigned m_Posture;           // +0x20
    Costume m_Cost;               // +0x24  4+8+1 dwords = 0x34 bytes
    char* m_Script;               // +0x58  heap-owned (malloc_strcpy); the idle script (Thorn file)
    unsigned m_BehaviorID;        // +0x5C
    unsigned m_VoiceID;           // +0x60
};

// AmbientScriptDescription — input to pub::GF::AmbientScriptCreate.
// Retail: ?AmbientScriptCreate@GF@pub@@YAKABUAmbientScriptDescription@@@Z (Server.dll 0x384e0).
// Layout from AmbientScriptProperties::init (three dwords and a raw char const* at +0x0c)
// and pub::GF::AmbientScriptCreate (the session filter at +0x10). Nothing reads past it.
// Lives here (not Pub.h) because it pairs with the other pub::GF
// property-bag classes below.
struct AmbientScriptDescription
{
    unsigned roomID;      // +0x00  BaseDB room/location key (BaseDB::FindLocation)
    unsigned scriptID;    // +0x04
    unsigned flags;       // +0x08  only the low byte is read (AmbientScriptProperties::init)
    char const* name;     // +0x0C
    // +0x10. pub::GF::AmbientScriptCreate reads one dword here (.text:06d1851a `MOV EAX,[ESI+0x10]`) and FUN_06d15390 /
    // FUN_06d12520 store it as the new record's session filter (record+0x04,
    // .text:06d1267f), the value FUN_06d11b50 compares against each session id.
    unsigned filter;
};

// Ctor 0xbb7a0, dtor/destroy 0xbb7c0, clear 0xbb7f0,
// marshal 0xbb810, unmarshal 0xbb880, operator= 0xbb8e0, init 0xbb930). Backs
// Server.dll's pub::GF::AmbientScriptCreate (see PubGF.cpp / BaseDB::CreateAmbientScript).
// Same small "network property bag" shape as MissionVendorProperties/NewsBroadcastProperties
// above, just simpler: no FmtStr members -- Name is a plain heap string copied out of
// AmbientScriptDescription::Name's raw head pointer.
// Retail size 0x14.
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
    unsigned long GetKey() const;  // retail ?get_key@...@@QBEKXZ (K = unsigned long)

public:
    void SetKey(int value) { m_Key = value; }
    unsigned GetRoomID() const { return m_RoomID; }
    unsigned GetScriptID() const { return m_ScriptID; }
    bool HasFlag() const { return m_Flag; }
    char* GetName() const { return m_Name; }

private:
    // Key defaults to -1; init() resets it to 0 (retail quirk). The registration helper
    // (Server.dll FUN_06d12520, RoomEntry::CreateAmbientScript) then stores the allocated
    // handle directly (.text:06d1267d); there is no setter.
    int m_Key;                // +0x00  default -1; 0 right after init(); handle id once registered
    unsigned m_RoomID;        // +0x04  from AmbientScriptDescription::RoomId
    unsigned m_ScriptID;      // +0x08  from AmbientScriptDescription::ScriptId
    bool m_Flag;             // +0x0C  from AmbientScriptDescription::Flags (low byte); default true
    char* m_Name;             // +0x10  heap-owned (malloc_strcpy/malloc_strfree)
};

// AmbientScriptInfo::Type: the kind of a room's "scene =" line (ambient | traffic | once).
enum AmbientScriptType
{
    AMBIENT_SCRIPT_AMBIENT = 1,
    AMBIENT_SCRIPT_TRAFFIC = 2,    // obsolete, read_ambient_script warns
    AMBIENT_SCRIPT_ONCE = 3,
};
// ---------------------------------------------------------------------------
// AmbientScriptInfo -- retail Common.dll exports four members and nothing else
// (ctor 0x06274130, dtor and destroy 0x06274140 -- one body, clear 0x062ee230).
// No module of the retail game imports any of them (grep of every EXE\Disasm
// listing), and inside Common.dll the ctor/dtor/destroy have no caller at all.
// The two in-DLL CALLs to 0x062ee230 (.text:0628bda8 in
// PhySys::CalcClosestPointOnSynapse, .text:062ed9d0 in the SystemManager ambient
// gate) are /OPT:ICF folds of other types' "zero three dwords" members onto this
// address: the first zeroes a Vector, the second a 3-int flag buffer whose +4
// receives 1/2/3 -- not an owned string -- so neither object is an
// AmbientScriptInfo.
//
// Layout: three dwords -- the one record of a room's "scene =" line. RoomData keeps
// them behind pointers in its +0x1b4 vector: FUN_06279920 news 0xC bytes and zeroes the
// three dwords (the ctor inlined), read_ambient_script (062753d9..062753e4) writes the
// type to +0x00, malloc_strcpy's the script to +0x04 and stores the priority id at +0x08,
// and the purge FUN_062798b0 frees +0x04 then the node (the dtor). freelancer.exe reads
// the three fields directly (RoomControl scene start, FUN_0044a54d..0x0044a65f).
// ---------------------------------------------------------------------------
struct COMMON_API AmbientScriptInfo
{
    AmbientScriptInfo();
    ~AmbientScriptInfo();
    // Retail exports no operator= (dumpbin EXE\Common.dll: ctor, dtor, clear, destroy only),
    // and nothing in src/ assigns an AmbientScriptInfo. Without this the implicit copy
    // assignment of a COMMON_API struct is exported. The implicit copy ctor is not exported
    // (absent from dumpbin bin\Common.dll), so it is left as is.
    AmbientScriptInfo& operator=(AmbientScriptInfo const&) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    int m_Type;               // +0x00  1 = ambient, 2 = traffic (obsolete), 3 = once
    char* m_Path;             // +0x04  the .thn script (malloc_strcpy; malloc_strfree in destroy)
    unsigned m_Priority;      // +0x08  CreateID(priority token), 0 without one; RtcSlider gate
};

// ---------------------------------------------------------------------------
// CostumeHint / BaseHint — serializable hint structs
// ---------------------------------------------------------------------------
// 0xb11e0/0xb11f0: BaseHint's ctor/copy-ctor touch only the vptr and the dword at +0x04,
// and CostumeHint's copy ctor (0xb1280) copies that dword before its own 13 at +0x08, so
// BaseHint is sizeof 8.
// Retail size 0x8.
struct COMMON_API CBaseHint  // retail: BaseHint
{
    CBaseHint();
    CBaseHint(CBaseHint const& other);
    virtual ~CBaseHint();
    CBaseHint& operator=(CBaseHint const& other);

    // ??_7BaseHint@@6B@ (.rdata:063a3700): slot 0 = scalar deleting dtor (06311210),
    // slots 1..3 = 06391fb0 `JMP [->MSVCRT::_purecall]`. Order matches
    // ??_7CostumeHint@@6B@ (.rdata:063a3714): Serialize, UnSerialize, CleanUp.
    virtual unsigned Serialize(unsigned char** outBuf) = 0;
    virtual void UnSerialize(unsigned char* buf, unsigned size) = 0;
    virtual void CleanUp(unsigned char* buf) = 0;

    unsigned GetKind() const { return m_Kind; }

protected:
    // Retail's own BaseHint ctor/copy-ctor never initialize this (copy ctor only
    // copies whatever the source has); CostumeHint::CostumeHint() (0xb1370) sets it
    // to 1 explicitly, consistent with a type-tag/kind discriminator for the
    // BaseHint-derived hint family (CostumeHint is the only known subclass).
    unsigned m_Kind;              // +0x04
};

// Retail size 0x3c.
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
    // The hinted costume. Every member treats it as one: the ctor (06311370) is the inline Costume ctor (part ids and count zeroed), the
    // copy ctor (06311280) copies all thirteen dwords, operator= (063112b0) is Costume's
    // count-bounded operator=, and Serialize / UnSerialize move exactly sizeof(Costume) = 0x34
    // bytes. Content's FUN_06eba720 fills it from a dialog Costume.
    Costume m_Cost;               // +0x08..+0x3B
};

// ---------------------------------------------------------------------------
// CBase — lightweight CObject-holding base. Retail ctor/copy-ctor (0x48250/0x48260)
// only ever touch this+4 (Object); sizeof is vtable+Object == 8 bytes, confirmed by
// IObjInspectImpl (IObjInspectImpl.h) embedding it inline at +0x0C (CBase vtable) /
// +0x10 (CObject* delegate) with no room for anything past Object. advise()/
// notify_of_destruction() are real CBase methods but retail ICF-folds them to a
// shared empty-body stub (ICF group @ 0x8d730) — ports as no-ops.
struct COMMON_API CBase
{
    CBase();
    CBase(CBase const& other);
    virtual ~CBase();
    CBase& operator=(CBase const& other);

    void Advise(bool flag);  // retail: advise
    void Cobject(CObject* obj);  // retail: cobject
    CObject* Cobject() const;  // retail: cobject
    long GetIndex() const;  // retail ?get_index@CBase@@QBEJXZ (J = long); retail: get_index
    void NotifyOfDestruction(void* ptr);  // retail: notify_of_destruction
    // Non-virtual read of m_Object for classes where IObjInspectImpl's virtual Cobject() hides
    // the one above.
    CObject* GetCObject() const { return m_Object; }

protected:
    CObject* m_Object;            // +0x04
};
