// The bar characters of a base (the people standing in a room while players are in it), the
// offers they carry and the bar scenes RTC scripts put into a room. The code is in BarCharacters.cpp.
//
// Retail: Content.dll.

#pragma once

#include "NPCs/NpcArchetypes.h"

#include "Common/Reputation.h"
#include "Common/FixedString.h"
#include "Common/FLIDMaker.h"
#include "Core/ContentRef.h"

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
struct CharacterEncounter;          // RTCScripts.h
class CRandomMissionLoader;         // RandomMission.h
struct CRandomMissionData;          // RandomMission.h

// The ref-counted offer objects a bar character carries derive from CContentRefObject
// (ContentRef.h).

// Bribe offer: a GF_NPC bribe with its price for one player.
class CBarBribeOffer : public CContentRefObject
{
public:
    int Price = 0;                  // RoundRmMoney(cost * Discount * 10)
    unsigned int Group = 0;         // the bribe's reputation group
    unsigned int IDs[3] = {};       // GetFactionHostileGroups
    float Discount = 0.0f;          // GetFeelingShortfall(rep, group, 0.6) = 0.6 - feeling
    // BaseNpcBribe::TextIDs: the mad-lib id of the offer text (BeginMadLib).
    int TextIDs = 0;
};

// A generated random mission and the loader that made it: a local of
// BaseNpc::ChooseOffer, then the body of CBarMissionOffer.
struct BarMissionOfferData
{
    CRandomMissionLoader* Loader = nullptr;
    CRandomMissionData* Mission = nullptr;      // CRandomMissionLoader::CreateMission
    FixedString<24> Type;                           // the GF_NPC "misn" type

    BarMissionOfferData()
    {
        Type.Clear();
    }
};

// Mission offer: a random mission generated for a bar character.
class CBarMissionOffer : public CContentRefObject
{
public:
    // The loader's reference moves in; nothing is AddRef'd.
    explicit CBarMissionOffer(BarMissionOfferData const* inData);
    // A held loader gets ReleaseMission (the mission), Release, and is cleared.
    ~CBarMissionOffer() override;

    BarMissionOfferData const& GetData() const { return m_Data; }

private:
    BarMissionOfferData m_Data;
};

// {kind, object} held by a bar character: a CBarBribeOffer, a CBarMissionOffer, a
// BaseNpcRumor const* or a BaseNpcKnow const*; only BAR_OFFER_BRIBE and BAR_OFFER_MISSION
// objects are ref-counted.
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
    int Kind = BAR_OFFER_NONE;
    union
    {
        CContentRefObject* Object;              // BAR_OFFER_BRIBE, BAR_OFFER_MISSION
        BaseNpcRumor const* Rumor;             // BAR_OFFER_RUMOR
        BaseNpcKnow const* Know;               // BAR_OFFER_KNOW
    };

    BarOffer() : Object(nullptr) {}
    BarOffer(BarOffer const& other);
    // Release the old object, copy, AddRef the new one.
    BarOffer& operator=(BarOffer const& other);
    // Release, then Kind = BAR_OFFER_NONE, Object = null.
    ~BarOffer();

    // The shared "release a bribe or mission object" step of the destructor and operator=.
    void ReleaseObject();

    // BaseSupport MISSION_RESPONSE: the player accepts the offer of character. Knowledge / bribe:
    // false when the cash is short, else
    // pay (knowledge adds the rumor, a bribe moves the reputation and rebuilds the vendor
    // offers); mission: start it unless the group already runs one; true otherwise.
    bool Accept(CContentPlayerState* state, BarCharacter* character);
};

// Input of CContentBase::AddBarCharacter. CContentBase::OnPlayerEnter and the BasePop
// builder fill it from a GF_NPC.
struct BarCharacterDesc
{
    BarCharacterDesc();

    unsigned int PlayerID;              // 0, session filter of the character
    unsigned int Affiliation;           // not initialised by the ctor
    int IndividualName;                 // not initialised by the ctor
    Costume Appearance;                 // parts and count zeroed by the ctor
    unsigned int Voice;                 // not initialised by the ctor
    unsigned int RoomID;                // not initialised by the ctor
    int Placement;
    FixedString<32> Role;                   // empty
    FixedString<64> Fidget;                 // empty
    IDString Nickname;                 // cleared
};

// A bar character: one pub::GF character in a base room, the value of
// BaseRoomState::Characters.
struct BarCharacter
{
    // ++g_BarCharacterCount.
    BarCharacter();
    // Member-wise, then ++g_BarCharacterCount.
    BarCharacter(BarCharacter const& other);
    BarCharacter& operator=(BarCharacter const& other) = delete;
    // --g_BarCharacterCount, then the offer.
    ~BarCharacter();

    // pub::GF::CharacterCreate from desc.
    void Create(BarCharacterDesc const* desc);
    // Destroy the old behavior, attach the new one.
    void SetBehavior(unsigned long newBehavior);
    // Offer = *newOffer.
    void SetOffer(BarOffer const* newOffer);
    // BaseSupport GF_OBJ_SELECT.
    void CountTalk() { ++TalkCount; }

    int UseCount;                  // 1; one per player visit holding it
    unsigned long Behavior;         // -1, pub::GF::CharacterBehaviorCreate handle
    // The original has an int here that only the copy constructor writes; nothing reads it.
    unsigned int CharacterID;       // 0, pub::GF::CharacterCreate
    unsigned int RoomID;
    unsigned int Affiliation;
    int Placement;
    FixedString<32> Role;               // empty
    unsigned int PlayerID;
    int Gender;                     // -1, pub::GF::GetCostumeSkeletonGender
    unsigned int Voice;
    IDString Nickname;             // cleared
    // 0; ++ by CountTalk (BaseSupport GF_OBJ_SELECT); non-zero picks the bartender scripts
    // GSEG_D01FG/GSEG_D01FGM + GSEG_D02DP.
    int TalkCount;
    BarOffer Offer;
};

typedef std::list<BarCharacter> BarCharacterList;

// Incremented by the BarCharacter constructors, decremented by the destructor. Never read.
extern int g_BarCharacterCount;

// Scene id -> the base holding the scene. CContentBase::CreateBarScene inserts,
// CContentBase::RemoveBarScene erases; nothing reads it.
extern std::map<int, CContentBase*> g_BarSceneBases;

// BaseRoomState::Locks element: BaseRoomState::AddLock adds / counts.
struct BarPlacementLock
{
    unsigned int PlayerID;
    int Placement;
    int Count;                      // 1 on insert, ++ on a repeat
};

// Per-room bar state of a base (CContentBase::RoomStates): placement locks, characters and
// the visits holding them.
struct BaseRoomState
{
    std::list<BarPlacementLock> Locks;
    BarCharacterList Characters;
    std::list<BarCharacterList::iterator> CharacterRefs;   // one per visit

    // A Locks entry for (playerID, placement).
    bool HasLock(unsigned int playerID, int placement) const;
    // A character of playerID on placement.
    bool HasCharacter(unsigned int playerID, int placement) const;
    // ++Count of the entry, or push_back {.., .., 1}.
    void AddLock(unsigned int playerID, int placement);
    // The character of playerID whose Role matches role->Data (stricmp).
    bool FindCharacter(FixedString<32> const* role, unsigned int playerID,
                       BarCharacterList::iterator* outCharacter);
    // Characters of playerID.
    int CountCharacters(unsigned int playerID) const;
};

// One role of a CharacterEncounter (RTCScripts.h). CContentBase::CreateBarScene reads every
// field below; CContentBase::RemoveBarCharacter and BarScene::Release compare only
// Role.Data of their keepRoles vectors of it.
struct RTCScriptRole
{
    FixedString<32> Role;               // empty (Length 0) = no fixed character
    // The g_SpecificNpcs value of the "actor" / "npc" nickname (CreateID); the scene
    // creator copies its costume into the character description.
    NpcCharacterDesc const* Character;
    int Spot;                       // GetCharacterPlacementByName, -1 initially
    std::string Fidget;
};

// One bar scene (CContentBase::BarScenes) -- the characters an RTC script put into a room
// for one player, and the placements it locked there. Created by
// CContentBase::CreateBarScene, released by Release.
struct BarScene
{
    CContentBase* Base;
    int SceneID;
    unsigned int PlayerID;
    unsigned int RoomID;
    std::vector<int> Placements;                        // one AddLock each
    std::vector<BarCharacterList::iterator> Characters; // one use each

    // Unless the first character plays one of keepRoles, detach its behavior; drop one use
    // of every character (CContentBase::RemoveBarCharacter) and one count of every
    // placement lock.
    void Release(std::vector<RTCScriptRole> const* keepRoles);
};
