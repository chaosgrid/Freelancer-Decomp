// The base-side records: the mission vendor, news broadcast, character and ambient script
// properties and their descriptions, AmbientScriptInfo, BaseHint, CostumeHint and CBase.
//
// Network-serializable property bags, using FmtStr (common_text.h). Implemented in
// Bases/common_baseproperties.cpp.
//
// Retail: Common.dll.

#pragma once

#include "common_exports.h"
#include "common_csys.h"
#include "common_text.h" // FmtStr for MissionVendorProperties/NewsBroadcastProperties
#include "common_reputation.h" // bodypart, accessory, Costume, CostumeDescriptions
#include "common_marshalbuffer.h"

#include <cstddef>
#include <vector>

struct CObject;

// ---------------------------------------------------------------------------
// MissionVendorProperties / NewsBroadcastProperties / CharacterProperties
// Network-serializable property bags. Use FmtStr (common_text.h).
// ---------------------------------------------------------------------------

// The mission class of a vendor offer (MissionVendorOfferDescription / MissionVendorProperties::
// MissionClass), named as the icon textures get_icon_texture maps it to; any other value has no
// icon.
enum EMissionClass
{
    kMissionClassDestroy = 1,
    kMissionClassDestroyInstallation = 2,
    kMissionClassAssassinate = 3,
    kMissionClassDestroyContraband = 4,
    kMissionClassBountyOffer = 5,
    kMissionClassRetrieveMissingItem = 6,
};
// Property bag description structs
struct MissionVendorOfferDescription
{
    // Content.dll FUN_06f04b10 (06f04b10-06f04b89, thiscall; the end of each loop pass of
    // FUN_06f047e0 at 06f049cf and its EH state 5 funclet 06faccc2): FmtStr::destroy on +0x10,
    // +0x28, +0x40, then the members' ~FmtStr (+0x40, +0x28, +0x10).
    ~MissionVendorOfferDescription()
    {
        Title.destroy();
        Description.destroy();
        Briefing.destroy();
    }

    // +0x00. init() copies it to MissionVendorProperties+0x04, which Server.dll's BaseDB::create_mission_vendor
    // (FUN_06d14dc0, .text:06d14dcb `MOV EAX,[EDI+0x4]`) looks up in the BASE map.
    unsigned BaseId;
    // +0x04 / +0x08: the offer id and kind (2 = vendor offer) the client sends back in
    // IServer::MissionResponse (nn_mission_vendor) and Content reads as
    // FMissionOfferAcceptMsg {OfferId, Kind} (BaseSupport msg 0x2c).
    unsigned OfferId;
    unsigned OfferKind;
    unsigned MissionClass;
    FmtStr Title;
    FmtStr Description;
    FmtStr Briefing;
    unsigned IconTextureId;
    // +0x5c. pub::GF::MissionVendorOfferCreate reads it (.text:06d1834a
    // `MOV EAX,[ESI+0x5c]`) and hands it to BaseDB as the record's session
    // filter (0 = every session). init() does not touch it.
    unsigned Filter;
};

struct NewsBroadcastDescription
{
    // +0x00. init() copies it to NewsBroadcastProperties+0x04, the key BaseDB::create_news_broadcast
    // (FUN_06d15140, .text:06d1514b) looks up in the BASE map.
    unsigned BaseId;
    // The rest from news.ini [NewsItem] keys (content FUN_06eb40c0).
    bool bBreaking;          // +0x04 "breaking"
    bool bAutoselect;        // +0x05 "autoselect"
    unsigned Icon;           // +0x08 "icon": critical 1, world 2, mission 3, system 4, faction 5, universe 6
    FmtStr CategoryName;     // +0x0C "category"
    FmtStr Headline;         // +0x24 "headline"
    FmtStr Text;             // +0x3C "text"
    char const* LogoTexture; // +0x54 "logo"
    char const* AudioName;   // +0x58 "audio"
    // +0x5c. pub::GF::NewsBroadcastCreate's session filter (.text:06d1846a
    // `MOV EAX,[ESI+0x5c]`); init() does not touch it.
    unsigned Filter;
};

struct CharacterDescription
{
    // A room/location id, not a system id: CharacterProperties::init copies it to +0x08
    // (.text:0632dc20), and Server.dll's FUN_06d14870 (.text:06d1487b) keys BaseDB's
    // LOCATION tree (BaseDB+0x1c) by it.
    unsigned RoomId;
    Costume Cost;
    // +0x38 / +0x44 / +0x4c: init copies them to CharacterProperties' NameIds / BehaviorId /
    // VoiceId (.text:0632dc25, 0632dc95, 0632dc9e). Content's FBarCharacter::Create (06ea7d20)
    // stores the individual name into +0x38, -1 into +0x44 and the voice into +0x4c.
    unsigned NameIds;
    unsigned FactionId;
    char const* Script;
    unsigned BehaviorId;
    char const* Location;
    unsigned VoiceId;
    // +0x50. pub::GF::CharacterCreate reads it (.text:06d17f6a) and FUN_06d120b0 stores it as
    // the new node's session filter at node+0x04 (.text:06d12205); FUN_06d11b50 tests it
    // before every per-session dispatch, 0 meaning every session. init() never touches it.
    unsigned Filter;
};

class COMMON_API MissionVendorProperties
{
public:
    MissionVendorProperties();
    MissionVendorProperties(MissionVendorProperties const& Other);
    ~MissionVendorProperties();
    MissionVendorProperties& operator=(MissionVendorProperties const& Other);

    void clear();
    void destroy();
    void init(MissionVendorOfferDescription const& Desc);
    void marshal(class MarshalBuffer* Buf) const;
    void unmarshal(class MarshalBuffer* Buf);
    unsigned long get_key() const;  // retail ?get_key@...@@QBEKXZ (K = unsigned long)
    char const* get_icon_texture() const;

    // Public: Server.dll's BaseDB stamps the handle into Key (FUN_06d13070 .text:06d131c3)
    // and keys the offer by BaseId; retail has no setter or getter for either.
    int Key;                    // +0x00  default -1
    unsigned BaseId;            // +0x04
    unsigned OfferId;           // +0x08
    unsigned OfferKind;         // +0x0C
    unsigned MissionClass;      // +0x10  1=destroy,2=destroyinstall,3=assassinate,...
    FmtStr Title;               // +0x14  sizeof 0x18 (6 DWORDs)
    FmtStr Description;         // +0x2C
    FmtStr Briefing;            // +0x44
    // +0x5C. The name is a guess nothing confirms: freelancer.exe's NN_MissionVendor reads it
    // as the reward in credits (0x0048ca94..0x0048cab7: nonzero -> FmtStr mad-lib 0x732 +
    // append_int(value), zero -> mad-lib 0x741). The icon comes from +0x10 instead.
    unsigned IconTextureId;
};

// 0x14 header + three FmtStr at 0x18 each = 0x5C, plus the icon id.
static_assert(sizeof(MissionVendorProperties) == 0x60, "MissionVendorProperties sizeof 0x60");

// Retail Common.dll class carrying a client's accept/decline response (with an optional
// FmtStr reason) to a mission vendor offer. Not to be confused with the
// unrelated free function pub::GF::MissionVendorAcceptance (server_pub.cpp), which sends
// this same data (handle/accepted/reason/session) over the wire but does not use this
// class's marshal format directly.
class COMMON_API MissionVendorAcceptance
{
public:
    MissionVendorAcceptance();
    MissionVendorAcceptance(MissionVendorAcceptance const& Other);
    ~MissionVendorAcceptance();
    MissionVendorAcceptance& operator=(MissionVendorAcceptance const& Other);

    void clear();
    void destroy();
    void marshal(class MarshalBuffer* Buf) const;
    void unmarshal(class MarshalBuffer* Buf);
    // 0x06261d90 ?get_key@MissionVendorAcceptance@@QBEKXZ: MOV EAX,[ECX] / RET (ICF-shared
    // with AmbientScriptProperties::get_key and other "return the first dword" getters).
    unsigned long get_key() const;

    // Public: Server.dll's FUN_06d13270 fills a local one field by field (.text:06d1329f)
    // before marshalling it.
    int Key;              // +0x00  default -1
    unsigned TargetId;     // +0x04
    bool bAccepted;        // +0x08
    FmtStr Reason;         // +0x0C  sizeof 0x18
};

static_assert(sizeof(MissionVendorAcceptance) == 0x24, "MissionVendorAcceptance sizeof 0x24");

class COMMON_API NewsBroadcastProperties
{
public:
    NewsBroadcastProperties();
    NewsBroadcastProperties(NewsBroadcastProperties const& Other);
    ~NewsBroadcastProperties();
    NewsBroadcastProperties& operator=(NewsBroadcastProperties const& Other);

    void clear();
    void destroy();
    void init(NewsBroadcastDescription const& Desc);
    void marshal(class MarshalBuffer* Buf) const;
    void unmarshal(class MarshalBuffer* Buf);
    unsigned long get_key() const;  // retail ?get_key@...@@QBEKXZ (K = unsigned long)
    char const* get_logo_texture() const;

    // Public: Server.dll's BaseDB stamps Key (FUN_06d13350 .text:06d134a3) and keys the
    // broadcast by BaseId.
    int Key;                    // +0x00  default -1
    unsigned BaseId;            // +0x04
    bool bBreaking;             // +0x08  from NewsBroadcastDescription::bBreaking
    bool bAutoselect;           // +0x09  from NewsBroadcastDescription::bAutoselect (+2 bytes padding follows)
    unsigned Icon;              // +0x0C  from NewsBroadcastDescription::Icon
    FmtStr CategoryName;        // +0x10
    FmtStr Headline;            // +0x28  the list entry and the story title (freelancer nn_news)
    FmtStr Text;                // +0x40  the story text
    char* LogoTexture;          // +0x58  heap-owned (malloc_strcpy/malloc_strfree); nullptr => fall back to "genericnews"
    unsigned AudioId;           // +0x5C  CreateID() of NewsBroadcastDescription::AudioName
};

static_assert(sizeof(NewsBroadcastProperties) == 0x60, "NewsBroadcastProperties sizeof 0x60");

class COMMON_API CharacterProperties
{
public:
    CharacterProperties();
    ~CharacterProperties();
    CharacterProperties& operator=(CharacterProperties const& Other);

    void destroy();
    void init(CharacterDescription const& Desc);
    void marshal(class MarshalBuffer* Buf) const;
    void unmarshal(class MarshalBuffer* Buf);
    unsigned long get_key() const;  // retail ?get_key@...@@QBEKXZ (K = unsigned long)

    // Public: Server.dll's BaseDB writes these directly (FUN_06d11ee0 / FUN_06d120b0 /
    // FUN_06d14ac0); retail has no setters.
    //   +0x00 the pool handle FUN_06d120b0 / FUN_06d11ee0 store (get_key()),
    //   +0x04 the owning player's session (FUN_06d11ee0 .text:06d11f51, matched
    //         by BaseDB::exit_location, FUN_06d143e0),
    //   +0x08 the room (FUN_06d14870 .text:06d1487b keys the LOCATION map by it),
    //   +0x5c the script-behaviour handle (FUN_06d14ac0 .text:06d14b5f).
    unsigned Key;               // +0x00
    unsigned SessionId;         // +0x04
    unsigned RoomId;            // +0x08
    // +0x0C / +0x10 / +0x58: init fills them from CharacterDescription's VoiceId / FactionId / Script, and freelancer.exe's
    // CharacterObject reads +0x0C as the ids of the name it shows (FUN_00444290 0x004447f6,
    // FUN_0041c770), +0x10 as the faction marked met on a click (FUN_00445c10 0x00445c32 and
    // FUN_00445720 0x004459ee), and +0x58 as the idle script it plays (0x00444812).
    unsigned NameIds;           // +0x0C
    unsigned FactionId;         // +0x10
    wchar_t* NameWide;          // +0x14  wide string
    // +0x1c / +0x20 / +0x60: Server's BaseDB stores CharType 1 for a player (.text:06d1201a) and 0 for a placed character
    // (.text:06d121fb), with the placement's posture (.text:06d12202); freelancer.exe's
    // RoomControl matches both against the placement's char type and posture, and
    // CharacterObject treats CharType 1 as the shared-deform player. VoiceId is
    // CreateID(voice) on the server (.text:06d12005) and Content's voice on a bar character.
    char* NameAnsi;             // +0x18  heap-owned (malloc_strcpy); the character-placement name
    unsigned CharType;          // +0x1C
    unsigned Posture;           // +0x20
    Costume Cost;               // +0x24  4+8+1 dwords = 0x34 bytes
    char* Script;               // +0x58  heap-owned (malloc_strcpy); the idle script (Thorn file)
    unsigned BehaviorId;        // +0x5C
    unsigned VoiceId;           // +0x60
};

// AmbientScriptDescription — input to pub::GF::AmbientScriptCreate.
// Retail: ?AmbientScriptCreate@GF@pub@@YAKABUAmbientScriptDescription@@@Z (Server.dll 0x384e0).
// Layout from AmbientScriptProperties::init (three dwords and a raw char const* at +0x0c)
// and pub::GF::AmbientScriptCreate (the session filter at +0x10). Nothing reads past it.
// Lives here (not server_pub.h) because it pairs with the other pub::GF
// property-bag classes below.
struct AmbientScriptDescription
{
    unsigned RoomId;      // +0x00  BaseDB room/location key (BaseDB::find_location)
    unsigned ScriptId;    // +0x04
    unsigned Flags;       // +0x08  only the low byte is read (AmbientScriptProperties::init)
    char const* Name;     // +0x0C
    // +0x10. pub::GF::AmbientScriptCreate reads one dword here (.text:06d1851a `MOV EAX,[ESI+0x10]`) and FUN_06d15390 /
    // FUN_06d12520 store it as the new record's session filter (record+0x04,
    // .text:06d1267f), the value FUN_06d11b50 compares against each session id.
    unsigned Filter;
};

// Ctor 0xbb7a0, dtor/destroy 0xbb7c0, clear 0xbb7f0,
// marshal 0xbb810, unmarshal 0xbb880, operator= 0xbb8e0, init 0xbb930). Backs
// Server.dll's pub::GF::AmbientScriptCreate (see server_pub.cpp / BaseDB::create_ambient_script).
// Same small "network property bag" shape as MissionVendorProperties/NewsBroadcastProperties
// above, just simpler: no FmtStr members -- Name is a plain heap string copied out of
// AmbientScriptDescription::Name's raw head pointer.
class COMMON_API AmbientScriptProperties
{
public:
    AmbientScriptProperties();
    ~AmbientScriptProperties();
    AmbientScriptProperties& operator=(AmbientScriptProperties const& Other);

    void clear();
    void destroy();
    void init(AmbientScriptDescription const& Desc);
    void marshal(class MarshalBuffer* Buf) const;
    void unmarshal(class MarshalBuffer* Buf);
    unsigned long get_key() const;  // retail ?get_key@...@@QBEKXZ (K = unsigned long)

    // Key defaults to -1; init() resets it to 0 (retail quirk). The registration helper
    // (Server.dll FUN_06d12520, FRoomEntry::create_ambient_script) then stores the allocated
    // handle directly (.text:06d1267d); there is no setter.
    int Key;                // +0x00  default -1; 0 right after init(); handle id once registered
    unsigned RoomId;        // +0x04  from AmbientScriptDescription::RoomId
    unsigned ScriptId;      // +0x08  from AmbientScriptDescription::ScriptId
    bool bFlag;             // +0x0C  from AmbientScriptDescription::Flags (low byte); default true
    char* Name;             // +0x10  heap-owned (malloc_strcpy/malloc_strfree)
};

static_assert(sizeof(AmbientScriptProperties) == 0x14, "AmbientScriptProperties sizeof 0x14");

// AmbientScriptInfo::Type: the kind of a room's "scene =" line (ambient | traffic | once).
enum EAmbientScriptType
{
    kAmbientScriptAmbient = 1,
    kAmbientScriptTraffic = 2,    // obsolete, read_ambient_script warns
    kAmbientScriptOnce = 3,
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

    void clear();
    void destroy();

    int Type;               // +0x00  1 = ambient, 2 = traffic (obsolete), 3 = once
    char* Path;             // +0x04  the .thn script (malloc_strcpy; malloc_strfree in destroy)
    unsigned Priority;      // +0x08  CreateID(priority token), 0 without one; RtcSlider gate
};

static_assert(sizeof(AmbientScriptInfo) == 0x0c, "AmbientScriptInfo sizeof 0x0c");

// ---------------------------------------------------------------------------
// CostumeHint / BaseHint — serializable hint structs
// ---------------------------------------------------------------------------
// 0xb11e0/0xb11f0: BaseHint's ctor/copy-ctor touch only the vptr and the dword at +0x04,
// and CostumeHint's copy ctor (0xb1280) copies that dword before its own 13 at +0x08, so
// BaseHint is sizeof 8.
struct COMMON_API BaseHint
{
    BaseHint();
    BaseHint(BaseHint const& Other);
    virtual ~BaseHint();
    BaseHint& operator=(BaseHint const& Other);

    // ??_7BaseHint@@6B@ (.rdata:063a3700): slot 0 = scalar deleting dtor (06311210),
    // slots 1..3 = 06391fb0 `JMP [->MSVCRT::_purecall]`. Order matches
    // ??_7CostumeHint@@6B@ (.rdata:063a3714): Serialize, UnSerialize, CleanUp.
    virtual unsigned Serialize(unsigned char** OutBuf) = 0;
    virtual void UnSerialize(unsigned char* Buf, unsigned Size) = 0;
    virtual void CleanUp(unsigned char* Buf) = 0;

    // Retail's own BaseHint ctor/copy-ctor never initialize this (copy ctor only
    // copies whatever the source has); CostumeHint::CostumeHint() (0xb1370) sets it
    // to 1 explicitly, consistent with a type-tag/kind discriminator for the
    // BaseHint-derived hint family (CostumeHint is the only known subclass).
    unsigned Kind;              // +0x04
};

static_assert(sizeof(BaseHint) == 0x08, "BaseHint sizeof 0x08 (vtable + Kind)");
static_assert(offsetof(BaseHint, Kind) == 0x04, "BaseHint+0x04 kind");

struct COMMON_API CostumeHint : public BaseHint
{
    CostumeHint();
    CostumeHint(CostumeHint const& Other);
    virtual ~CostumeHint();
    CostumeHint& operator=(CostumeHint const& Other);

    unsigned Serialize(unsigned char** OutBuf) override;
    void UnSerialize(unsigned char* Buf, unsigned Size) override;
    void CleanUp(unsigned char* Buf) override;

    // The hinted costume. Every member treats it as one: the ctor (06311370) is the inline Costume ctor (part ids and count zeroed), the
    // copy ctor (06311280) copies all thirteen dwords, operator= (063112b0) is Costume's
    // count-bounded operator=, and Serialize / UnSerialize move exactly sizeof(Costume) = 0x34
    // bytes. Content's FUN_06eba720 fills it from a dialog Costume.
    Costume Cost;               // +0x08..+0x3B
};

static_assert(sizeof(CostumeHint) == 0x3C, "CostumeHint sizeof 0x3C (BaseHint + Costume)");
static_assert(offsetof(CostumeHint, Cost) == 0x08, "CostumeHint+0x08 costume");

// ---------------------------------------------------------------------------
// CBase — lightweight CObject-holding base. Retail ctor/copy-ctor (0x48250/0x48260)
// only ever touch this+4 (Object); sizeof is vtable+Object == 8 bytes, confirmed by
// IObjInspectImpl (common_iface.h) embedding it inline at +0x0C (CBase vtable) /
// +0x10 (CObject* delegate) with no room for anything past Object. advise()/
// notify_of_destruction() are real CBase methods but retail ICF-folds them to a
// shared empty-body stub (ICF group @ 0x8d730) — ports as no-ops.
struct COMMON_API CBase
{
    CBase();
    CBase(CBase const& Other);
    virtual ~CBase();
    CBase& operator=(CBase const& Other);

    void advise(bool bFlag);
    void cobject(CObject* Obj);
    CObject* cobject() const;
    long get_index() const;  // retail ?get_index@CBase@@QBEJXZ (J = long)
    void notify_of_destruction(void* Ptr);

    CObject* Object;            // +0x04
};
