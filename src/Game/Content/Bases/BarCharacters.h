// The bar characters of a base (the people standing in a room while players are in it), the
// offers they carry and the bar scenes RTC scripts put into a room. The code is in BarCharacters.cpp.
//
// Retail: Content.dll, TU17 (06ea7750-06eb2670).

#pragma once

#include "NPCs/NpcArchetypes.h"

#include "Common/Reputation.h"
#include "Common/FixedString.h"  // TString
#include "Common/FLIDMaker.h"    // IDString
#include "Core/ContentRef.h"     // CContentRefObject (vtable 06fb43f8)

#include <list>
#include <map>
#include <string>
#include <vector>

struct BarCharacter;
struct BaseNpcRumor;                // BaseDB.h
struct BaseNpcKnow;                 // BaseDB.h
struct CContentBase;                // BaseDB.h
struct CContentPlayerState;         // ContentPlayerState.h
struct NpcCharacterDesc;            // NpcArchetypes.h
struct CharacterEncounter;          // RTCScripts.h (TU23)
class CRandomMissionLoader;         // RandomMission.h (TU47)
struct CRandomMissionData;          // RandomMission.h (TU27)

// The ref-counted offer objects a bar character carries derive from CContentRefObject
// (ContentRef.h, vtable 06fb43f8); the derived dtors reset the vptr to it
// (FUN_06ea7b90 06ea7bde).

// Bribe offer (new 0x24 in FUN_06ea8370 06ea893f, vtable 06fb443c: AddRef, Release,
// FUN_06f06eb0 empty deleting dtor).
class CBarBribeOffer : public CContentRefObject
{
public:
    int m_Price = 0;                  // +0x08 FUN_06f35b50(ftol(cost * Discount * 10))
    unsigned int m_Group = 0;         // +0x0c the bribe's reputation group
    unsigned int m_IDs[3] = {};       // +0x10 GetFactionHostileGroups (TU48 FUN_06f50e10)
    float m_Discount = 0.0f;          // +0x1c FUN_06f50ea0(rep, group, 0.6) = 0.6 - feeling
    int m_TextIDs = 0;                // +0x20 BaseNpcBribe::m_TextIDs: the mad-lib id of the
                                    // offer text (TU34 FUN_06f019c0 begin_mad_lib)
};

// A generated random mission and the loader that made it (0x20 bytes): a local of
// FUN_06ea8370, filled by TU35 FUN_06f041c0, then the body of CBarMissionOffer.
struct BarMissionOfferData
{
    CRandomMissionLoader* loader = nullptr;     // +0x00 FUN_06f4d220
    CRandomMissionData* mission = nullptr;      // +0x04 CRandomMissionLoader::CreateMission
    FixedString<24> type;                           // +0x08 the GF_NPC "misn" type

    BarMissionOfferData()
    {
        type.Clear();
    }
};

// Mission offer (new 0x2c in FUN_06ea8370 06ea8727, vtable 06fb43ec: AddRef, Release,
// deleting dtor over FUN_06ea7b90).
class CBarMissionOffer : public CContentRefObject
{
public:
    // Inlined in FUN_06ea8370; the copy is FUN_06eb2060. The loader's reference moves in;
    // nothing is AddRef'd.
    explicit CBarMissionOffer(BarMissionOfferData const* inData);
    // FUN_06ea7b90: a held loader gets slot 5 (the mission), Release, and is cleared.
    ~CBarMissionOffer() override;

    BarMissionOfferData const& GetData() const { return m_Data; }

private:
    BarMissionOfferData m_Data;                  // +0x08
};

// {kind, object} held by a bar character (8 bytes). Kind 1 = CBarBribeOffer, 2 =
// CBarMissionOffer, 3 = BaseNpcRumor const*, 4 = BaseNpcKnow const*; only kinds 1 and 2
// are ref-counted.
enum BarOfferKind
{
    BAR_OFFER_NONE = 0,
    BAR_OFFER_BRIBE = 1,
    BAR_OFFER_MISSION = 2,
    BAR_OFFER_RUMOR = 3,
    BAR_OFFER_KNOW = 4,
};

struct BarOffer
{
    int m_Kind = BAR_OFFER_NONE;                  // +0x00
    union
    {
        CContentRefObject* object;              // kinds 1, 2
        BaseNpcRumor const* rumor;             // kind 3
        BaseNpcKnow const* know;               // kind 4
    };                                          // +0x04

    BarOffer() : object(nullptr) {}
    // FUN_06eb15b0 06eb16b7-06eb16e2 (the copy inside the character copy).
    BarOffer(BarOffer const& other);
    // FUN_06ea8cd0 (thiscall, RET 4): release the old object, copy, AddRef the new one.
    BarOffer& operator=(BarOffer const& other);
    // FUN_06ea7c30: release, then Kind = 0, Object = 0.
    ~BarOffer();

    // The shared "release kinds 1 and 2" step of FUN_06ea7c30 / FUN_06ea8cd0.
    void ReleaseObject();

    // FUN_06ea8d50 (thiscall, RET 8; caller BaseSupport msg 0x2c 06eb52c2): the player
    // accepts the offer of Character. Knowledge / bribe: false when the cash is short, else
    // pay (knowledge adds the rumor, a bribe moves the reputation and rebuilds the vendor
    // offers); mission: start it unless the group already runs one; true otherwise.
    bool Accept(CContentPlayerState* state, BarCharacter* character);
};

// Input of CContentBase::AddBarCharacter (0xb8 bytes). Ctor FUN_06ea7bf0; FUN_06eaa3e0 and
// the BasePop builder fill it from a GF_NPC.
struct BarCharacterDesc
{
    BarCharacterDesc();                // FUN_06ea7bf0

    unsigned int playerID;              // +0x00 0, session filter of the character
    unsigned int affiliation;           // +0x04 not initialised by the ctor
    int individualName;                 // +0x08 not initialised by the ctor
    Costume appearance;                 // +0x0c parts and count zeroed by the ctor
    unsigned int voice;                 // +0x40 not initialised by the ctor
    unsigned int roomID;                // +0x44 not initialised by the ctor
    int placement;                      // +0x48 -1
    FixedString<32> role;                   // +0x4c empty
    FixedString<64> fidget;                 // +0x70 empty
    IDString nickname;                 // +0xb4 cleared
};

// A bar character (0x5c bytes; value of BaseRoomState::Characters, node 0x64). Built on
// the stack by FUN_06ea9340, copied into the list by FUN_06eb15b0, destroyed by
// FUN_06ea7c80.
struct BarCharacter
{
    // FUN_06ea9340 06ea9361-06ea93af (inlined ctor, ++g_BarCharacterCount).
    BarCharacter();
    // FUN_06eb15b0: member-wise, then ++g_BarCharacterCount (06eb16e4).
    BarCharacter(BarCharacter const& other);
    BarCharacter& operator=(BarCharacter const& other) = delete;
    // FUN_06ea7c80: --g_BarCharacterCount, then the offer.
    ~BarCharacter();

    // FUN_06ea7d20 (thiscall, RET 4): pub::GF::CharacterCreate from Desc.
    void Create(BarCharacterDesc const* desc);
    // FUN_06ea7ce0 (thiscall, RET 4): destroy the old behavior, attach the new one.
    void SetBehavior(unsigned long newBehavior);
    // FUN_06ea7ef0 (thiscall, RET 4): Offer = NewOffer.
    void SetOffer(BarOffer const* newOffer);
    // FUN_06ea7ee0 (caller BaseSupport msg 0x1b 06eb4c4d).
    void CountTalk() { ++m_TalkCount; }

    int m_UseCount;                  // +0x00 1; one per player visit holding it
    unsigned long m_Behavior;         // +0x04 -1, pub::GF::CharacterBehaviorCreate handle
    int Field_0x08;                 // +0x08 left unset by the ctor (FUN_06ea9340) and Create;
                                    // only copied (FUN_06eb15b0); no reader in the port
    unsigned int m_CharacterID;       // +0x0c 0, pub::GF::CharacterCreate
    unsigned int m_RoomID;            // +0x10 0
    unsigned int m_Affiliation;       // +0x14 -1
    int m_Placement;                  // +0x18 -1
    FixedString<32> m_Role;               // +0x1c empty
    unsigned int m_PlayerID;          // +0x40 0
    int m_Gender;                     // +0x44 -1, pub::GF::GetCostumeSkeletonGender
    unsigned int m_Voice;             // +0x48 0
    IDString m_Nickname;             // +0x4c cleared
    int m_TalkCount;                  // +0x50 0; ++ by CountTalk (BaseSupport msg 0x1b);
                                    // non-zero picks the bartender scripts 0xd/0xe + 0x15
                                    // (TU34 FUN_06f01420)
    BarOffer m_Offer;                // +0x54
};

typedef std::list<BarCharacter> BarCharacterList;

// DAT_06fceec4: incremented by the inlined ctor (FUN_06ea9340, FUN_06ea9640) and by the list
// copy FUN_06eb15b0 (06eb16e4), decremented by FUN_06ea7c80. Never read.
extern int g_BarCharacterCount;

// DAT_06fcee5c (static init LAB_06ea7a60, _Multi = 0, atexit FUN_06ea7a90): scene id -> the
// base holding the scene. FUN_06ea9640 inserts (06ea96dd), FUN_06ea9fc0 erases; no reader
// in the retail listing (XREF[10]: init/atexit, 06ea96b9, 06eaa025-06eaa0cf).
extern std::map<int, CContentBase*> g_BarSceneBases;

// BaseRoomState::Locks element (0xc, node 0x14): FUN_06eac1c0 adds / counts.
struct BarPlacementLock
{
    unsigned int playerID;          // +0x00
    int placement;                  // +0x04
    int count;                      // +0x08 1 on insert, ++ on a repeat
};

// MBase +0x70 value (0x24 bytes): per-room bar state. Ctor FUN_06eacef0, copy
// FUN_06eae320, dtor FUN_06eacf80.
struct BaseRoomState
{
    std::list<BarPlacementLock> m_Locks;                     // +0x00
    BarCharacterList m_Characters;                           // +0x0c
    std::list<BarCharacterList::iterator> m_CharacterRefs;   // +0x18 one per visit

    // FUN_06eac160 (thiscall, RET 8): a Locks entry for (PlayerId, Placement).
    bool HasLock(unsigned int playerID, int placement) const;
    // FUN_06eac190 (thiscall, RET 8): a character of PlayerId on Placement.
    bool HasCharacter(unsigned int playerID, int placement) const;
    // FUN_06eac1c0 (thiscall, RET 8): ++Count of the entry, or push_back {.., .., 1}.
    void AddLock(unsigned int playerID, int placement);
    // FUN_06eac240 (thiscall, RET 0xc): the character of PlayerId whose Role matches
    // Role->Data (stricmp).
    bool FindCharacter(FixedString<32> const* role, unsigned int playerID,
                       BarCharacterList::iterator* outCharacter);
    // FUN_06eac2a0 (thiscall, RET 4): characters of PlayerId.
    int CountCharacters(unsigned int playerID) const;
};

// Element of the character encounter's +0x10 vector (0x3c bytes; CharacterEncounter,
// RTCScripts.h, TU23 loader FUN_06ed44a0 06ed4a51-06ed4ca7). The bar scene creator
// FUN_06ea9640 reads every field below; FUN_06ea94c0 / FUN_06eac2f0 compare only Role.Data
// (+4) of their KeepRoles vectors of it.
struct RTCScriptRole
{
    FixedString<32> role;               // +0x00 empty (Length 0) = no fixed character
    // +0x24: the g_SpecificNpcs value of the "actor" / "npc" nickname (CreateID); the scene
    // creator copies its costume into the character description (06ea9b6e-06ea9cb4).
    NpcCharacterDesc const* character;
    int spot;                       // +0x28 GetCharacterPlacementByName, -1 initially
    std::string fidget;             // +0x2c VC6 string, c_str() at 06ea9ce1
};

// MBase +0x98 list element (0x30 bytes, node alloc 0x38): one bar scene -- the characters an
// RTC script put into a room for one player, and the placements it locked there. Created by
// CContentBase::CreateBarScene (FUN_06ea9640), released by FUN_06eac2f0 and destroyed by
// FUN_06ea9f90 (the two vector destructors, member-wise here).
struct BarScene
{
    CContentBase* m_Base;                                 // +0x00
    int m_SceneID;                                        // +0x04 DAT_06fce2f8++
    unsigned int m_PlayerID;                              // +0x08
    unsigned int m_RoomID;                                // +0x0c
    std::vector<int> m_Placements;                        // +0x10 one AddLock each
    std::vector<BarCharacterList::iterator> m_Characters; // +0x20 one use each

    // FUN_06eac2f0 (thiscall, RET 4): unless the first character plays one of KeepRoles,
    // detach its behavior; drop one use of every character (FUN_06ea94c0) and one count of
    // every placement lock.
    void Release(std::vector<RTCScriptRole> const* keepRoles);
};
