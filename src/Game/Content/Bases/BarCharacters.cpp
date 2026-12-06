// The bar characters, their offers and the bar scenes declared in BarCharacters.h, and the
// offer choice of a GF_NPC (BaseNpc::ChooseOffer).
//
// Retail: Content.dll, TU17 (06ea7750-06eb2670).

#include "BarCharacters.h"

#include "BaseDB.h"              // CContentBase, BaseNpc
#include "BaseSupport.h"         // RefreshMissionVendorOffers
#include "Core/ContentPlayerState.h"
#include "Core/RandomIndex.h"
#include "NPCs/FactionProps.h"         // GetFactionHostileGroups (TU48 FUN_06f50e10)
#include "GenericScripts.h"      // PickFidgetScript
#include "MissionVendorOffers.h" // CreateBarMissionOffer (TU35 FUN_06f041c0)
#include "RandomMissions/RandomMission.h"       // CRandomMissionLoader
#include "RandomMissions/RandomMissionGen.h"    // RoundRmMoney (TU44 FUN_06f35b50)
#include "RTCScripts.h"          // CharacterEncounter (TU23)
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"     // CharacterBehaviorDescription
#include "Server/Pub.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <utility>

int g_BarCharacterCount = 0;     // DAT_06fceec4

// Types and helpers local to this file.
namespace
{
    // DAT_06fce2f8 (.data, 1): the next bar scene id, post-incremented by
    // CContentBase::CreateBarScene only.
    int g_BarSceneNextID = 1;

    // {kind, weight} of FUN_06ea8370's local choice vector (8 bytes, reserve 5).
    struct BarOfferChoice
    {
        int kind;
        float weight;
    };

    // {rumor, weight} of FUN_06ea8370 case 3 (8 bytes).
    struct BarRumorChoice
    {
        BaseNpcRumor const* rumor;
        float weight;
    };

    // FUN_06eace60 (also inlined at 06ea85a8). The weights are summed in x87 extended
    // precision (double here); only a sum equal to 0 returns end(). The pick is
    // float(rand() * 2^-15 (DAT_06fb4448) * float(sum)); the first element whose running sum
    // is >= the pick is taken, end() when none is.
    template <typename ChoiceType>
    typename std::vector<ChoiceType>::const_iterator PickWeighted(std::vector<ChoiceType> const& choices)
    {
        double sum = 0.0;
        for (typename std::vector<ChoiceType>::const_iterator it = choices.begin();
             it != choices.end(); ++it)
        {
            sum += it->weight;
        }
        float const sumF = (float)sum;
        if (sum == 0.0)
            return choices.end();

        float const pick = (float)((double)rand() *
                                              (double)(1.0f / 32768.0f) * sumF);
        double running = 0.0;
        for (typename std::vector<ChoiceType>::const_iterator it = choices.begin();
             it != choices.end(); ++it)
        {
            running += it->weight;
            if (pick <= running)
                return it;
        }
        return choices.end();
    }

    // The random-element idiom of FUN_06ea8370 (inlined three times): a vector of one is
    // taken without calling rand; otherwise index rand() * size / 0x8000.
    template <typename T>
    typename std::vector<T>::const_iterator PickRandom(std::vector<T> const& values)
    {
        if (values.empty())
            return values.end();
        int count = static_cast<int>(values.size());
        if (count - 1 == 0)
            return values.begin();
        return values.begin() + RandomIndex(count);
    }

    // TU48 FUN_06f50ea0 (06f50ea0-06f50ec9, cdecl): Base minus the feeling of Reputation
    // towards Group; pub::Reputation::GetReputation (IAT 06fb35e8) leaves 0 on failure.
    // A TU48 function kept local to this file.
    float GetFeelingShortfall(int reputation, unsigned int group, float base)
    {
        float feeling = 0.0f;
        pub::Reputation::GetReputation(reputation, group, feeling);
        return base - feeling;
    }
} // namespace

void BarOffer::ReleaseObject()
{
    if ((m_Kind == BAR_OFFER_MISSION || m_Kind == BAR_OFFER_BRIBE) && object != nullptr)
        object->Release();
}

BarOffer::BarOffer(BarOffer const& other)
    : m_Kind(other.m_Kind), object(other.object)
{
    if ((m_Kind == BAR_OFFER_MISSION || m_Kind == BAR_OFFER_BRIBE) && object != nullptr)
        object->AddRef();
}

// FUN_06ea8cd0 (06ea8cd0-06ea8d39). No self-assignment test in retail.
BarOffer& BarOffer::operator=(BarOffer const& other)
{
    ReleaseObject();
    object = nullptr;
    m_Kind = BAR_OFFER_NONE;
    m_Kind = other.m_Kind;
    object = other.object;
    if ((m_Kind == BAR_OFFER_MISSION || m_Kind == BAR_OFFER_BRIBE) && object != nullptr)
        object->AddRef();
    return *this;
}

// 06ea874e-06ea8773 with FUN_06eb2060 (06eb2060-06eb20c3).
CBarMissionOffer::CBarMissionOffer(BarMissionOfferData const* inData)
{
    m_Data.loader = inData->loader;
    m_Data.mission = inData->mission;
    m_Data.type = inData->type.data;
}

// FUN_06ea7b90 (06ea7b90-06ea7bef).
CBarMissionOffer::~CBarMissionOffer()
{
    if (m_Data.loader != nullptr)
    {
        m_Data.loader->ReleaseMission(m_Data.mission);
        m_Data.loader->Release();
        m_Data.loader = nullptr;
    }
}

// FUN_06ea7c30 (06ea7c30-06ea7c78).
BarOffer::~BarOffer()
{
    ReleaseObject();
    object = nullptr;
    m_Kind = BAR_OFFER_NONE;
}

// FUN_06ea7bf0 (06ea7bf0-06ea7c28).
BarCharacterDesc::BarCharacterDesc()
{
    playerID = 0;
    appearance.m_PartIDs[0] = 0;
    appearance.m_PartIDs[1] = 0;
    appearance.m_PartIDs[2] = 0;
    appearance.m_PartIDs[3] = 0;
    appearance.m_AccessoryCount = 0;
    placement = -1;
    role.Clear();
    fidget.Clear();
    nickname.Clear();
}

// FUN_06ea9340 06ea9361-06ea93af.
BarCharacter::BarCharacter()
    : m_UseCount(1), m_Behavior(0xffffffff), m_CharacterID(0), m_RoomID(0), m_Affiliation(NO_AFFILIATION),
      m_Placement(-1), m_PlayerID(0), m_Gender(-1), m_Voice(0), m_TalkCount(0)
{
    m_Role.Clear();
    m_Nickname.Clear();
    ++g_BarCharacterCount;
}

// FUN_06eb15b0 (the list node construct): member-wise; the copy counts like the ctor.
BarCharacter::BarCharacter(BarCharacter const& other)
    : m_UseCount(other.m_UseCount), m_Behavior(other.m_Behavior), Field_0x08(other.Field_0x08),
      m_CharacterID(other.m_CharacterID), m_RoomID(other.m_RoomID), m_Affiliation(other.m_Affiliation),
      m_Placement(other.m_Placement), m_Role(other.m_Role), m_PlayerID(other.m_PlayerID),
      m_Gender(other.m_Gender), m_Voice(other.m_Voice), m_Nickname(other.m_Nickname),
      m_TalkCount(other.m_TalkCount), m_Offer(other.m_Offer)
{
    ++g_BarCharacterCount;
}

// FUN_06ea7c80 (06ea7c80-06ea7cd8).
BarCharacter::~BarCharacter()
{
    --g_BarCharacterCount;
}

// FUN_06ea7d20 (06ea7d20-06ea7ed4).
void BarCharacter::Create(BarCharacterDesc const* desc)
{
    // The accessory slots past the count are not written in retail (stack garbage), zero
    // here.
    CharacterDescription character = {};
    character.roomID = desc->roomID;
    character.cost.m_PartIDs[0] = desc->appearance.m_PartIDs[0];
    character.cost.m_PartIDs[1] = desc->appearance.m_PartIDs[1];
    character.cost.m_PartIDs[2] = desc->appearance.m_PartIDs[2];
    character.cost.m_PartIDs[3] = desc->appearance.m_PartIDs[3];
    character.cost.m_AccessoryCount = desc->appearance.m_AccessoryCount;
    for (int index = 0; index < (int)desc->appearance.m_AccessoryCount; ++index)
        character.cost.m_AccessoryIDs[index] = desc->appearance.m_AccessoryIDs[index];
    character.factionID = 0xffffffff;
    character.behaviorID = 0xffffffff;

    pub::GF::GetCostumeSkeletonGender(character.cost, m_Gender);

    character.nameIDs = (unsigned int)desc->individualName;
    character.factionID = desc->affiliation;

    if (desc->fidget.length == 0)
    {
        // Retail puts the posture in the Desc argument's stack slot and ignores the call's
        // result: a failed lookup leaves the pointer bits.
        unsigned long posture = (unsigned long)reinterpret_cast<uintptr_t>(desc);
        pub::GF::GetCharacterPlacementPosture(desc->roomID, desc->placement, posture);
        character.script = PickFidgetScript(m_Gender, (int)posture);
    }
    else
    {
        character.script = desc->fidget.data;
    }

    character.behaviorID = 0xffffffff;
    if (desc->placement != -1)
        character.location = pub::GF::GetCharacterPlacementName(desc->roomID, desc->placement);
    else
        character.location = nullptr;
    character.voiceID = desc->voice;
    character.filter = desc->playerID;
    m_CharacterID = pub::GF::CharacterCreate(character);

    m_PlayerID = desc->playerID;
    m_Affiliation = desc->affiliation;
    m_RoomID = desc->roomID;
    m_Placement = desc->placement;
    m_Role = desc->role.data;
    m_Nickname = desc->nickname;
    m_Voice = desc->voice;
}

// FUN_06ea7ce0 (06ea7ce0-06ea7d11).
void BarCharacter::SetBehavior(unsigned long newBehavior)
{
    if (m_Behavior != 0xffffffff)
        pub::GF::CharacterBehaviorDestroy(&m_Behavior);
    pub::GF::CharacterSetBehavior(m_CharacterID, newBehavior);
    m_Behavior = newBehavior;
}

// FUN_06ea7ef0 (06ea7ef0-06ea7f59).
void BarCharacter::SetOffer(BarOffer const* newOffer)
{
    m_Offer = *newOffer;
}

// FUN_06ea8d50 (06ea8d50-06ea8f75, RET 8). Kind 3 (rumor) and 0 return true untouched.
bool BarOffer::Accept(CContentPlayerState* state, BarCharacter* character)
{
    switch (m_Kind)
    {
    case BAR_OFFER_KNOW:
    {
        // Retail reads the cash into the State argument slot; the compare is unsigned.
        int cash = (int)reinterpret_cast<intptr_t>(state);
        pub::Player::InspectCash(state->GetPlayerID(), cash);
        if ((unsigned int)cash < (unsigned int)know->m_Price)
            return false;
        pub::Player::AdjustCash(state->GetPlayerID(), -know->m_Price);
        state->AddRumor((unsigned int)know->m_InfoIDs);       // FUN_06f48db0
        return true;
    }

    case BAR_OFFER_MISSION:
    {
        // Retail builds a zeroed FmtStr local and never uses it.
        CBarMissionOffer* missionOffer = static_cast<CBarMissionOffer*>(object);
        BarMissionOfferData const* data = &missionOffer->GetData();
        FmtStr unused;
        FindContentPlayerState(state->GetPlayerID());                            // result unused
        if (state->GetGroupLiveMission() == 0)                               // FUN_06f487d0
        {
            unsigned int controller = pub::Controller::Create(
                "content.dll", data->type.data, data->mission, pub::Controller::ABOVE_NORMAL);
            state->JoinMissionAsGroup(controller, state->GetBaseRecord()->m_BaseID,
                                      &character->m_Nickname, false, 0);     // FUN_06f488b0
            pub::Controller::MissionResponseMessage msg;
            msg.offerID = controller;
            msg.kind = pub::Controller::MISSION_OFFER_CONTROLLER;
            msg.accepted = true;
            msg.playerID = state->GetPlayerID();
            pub::Controller::_SendMessage(controller, pub::Controller::Message::MISSION_RESPONSE, &msg);
        }
        return true;
    }

    case BAR_OFFER_BRIBE:
    {
        // Retail reads the cash into the Character argument slot.
        CBarBribeOffer* bribe = static_cast<CBarBribeOffer*>(object);
        int cash = (int)reinterpret_cast<intptr_t>(character);
        pub::Player::InspectCash(state->GetPlayerID(), cash);
        if ((unsigned int)cash < (unsigned int)bribe->m_Price)
            return false;
        pub::Player::AdjustCash(state->GetPlayerID(), -bribe->m_Price);
        ApplyFactionReputationChange(state->GetReputation(), bribe->m_Discount, bribe->m_Group,
                                     true);                                // FUN_06f50c50
        RefreshMissionVendorOffers(state);                                  // FUN_06eb55c0
        return true;
    }

    default:
        return true;
    }
}

// FUN_06eac160 (06eac160-06eac18b).
bool BaseRoomState::HasLock(unsigned int playerID, int placement) const
{
    for (std::list<BarPlacementLock>::const_iterator it = m_Locks.begin(); it != m_Locks.end(); ++it)
    {
        if (it->playerID == playerID && it->placement == placement)
            return true;
    }
    return false;
}

// FUN_06eac190 (06eac190-06eac1bb).
bool BaseRoomState::HasCharacter(unsigned int playerID, int placement) const
{
    for (BarCharacterList::const_iterator it = m_Characters.begin(); it != m_Characters.end(); ++it)
    {
        if (it->m_PlayerID == playerID && it->m_Placement == placement)
            return true;
    }
    return false;
}

// FUN_06eac1c0 (06eac1c0-06eac23d).
void BaseRoomState::AddLock(unsigned int playerID, int placement)
{
    for (std::list<BarPlacementLock>::iterator it = m_Locks.begin(); it != m_Locks.end(); ++it)
    {
        if (it->playerID == playerID && it->placement == placement)
        {
            ++it->count;
            return;
        }
    }
    BarPlacementLock lock;
    lock.playerID = playerID;
    lock.placement = placement;
    lock.count = 1;
    m_Locks.push_back(lock);
}

// FUN_06eac240 (06eac240-06eac293).
bool BaseRoomState::FindCharacter(FixedString<32> const* role, unsigned int playerID,
                                   BarCharacterList::iterator* outCharacter)
{
    for (BarCharacterList::iterator it = m_Characters.begin(); it != m_Characters.end(); ++it)
    {
        if (_stricmp(role->data, it->m_Role.data) == 0 && playerID == it->m_PlayerID)
        {
            *outCharacter = it;
            return true;
        }
    }
    return false;
}

// FUN_06eac2a0 (06eac2a0-06eac2bd).
int BaseRoomState::CountCharacters(unsigned int playerID) const
{
    int count = 0;
    for (BarCharacterList::const_iterator it = m_Characters.begin(); it != m_Characters.end(); ++it)
    {
        if (it->m_PlayerID == playerID)
            ++count;
    }
    return count;
}

// FUN_06ea9340 (06ea9340-06ea94b4).
BarCharacterList::iterator CContentBase::AddBarCharacter(BarCharacterDesc const* desc)
{
    BarCharacter character;
    character.Create(desc);                                             // FUN_06ea7d20
    std::map<unsigned int, BaseRoomState>::iterator state =
        m_RoomStates.insert(std::pair<unsigned int const, BaseRoomState>(desc->roomID,
                                                                        BaseRoomState())).first;
    state->second.m_Characters.push_front(character);
    return state->second.m_Characters.begin();
}

// FUN_06ea94c0 (06ea94c0-06ea95d9).
void CContentBase::RemoveBarCharacter(int /*Unused*/, BarCharacterList::iterator character,
                                      std::vector<RTCScriptRole> const* keepRoles)
{
    if (--character->m_UseCount != 0)
        return;

    if (keepRoles != nullptr)
    {
        // Case-sensitive (inline strcmp in retail).
        for (std::vector<RTCScriptRole>::const_iterator keep = keepRoles->begin();
             keep != keepRoles->end(); ++keep)
        {
            if (strcmp(keep->role.data, character->m_Role.data) == 0)
                return;
        }
    }

    // Retail does not test the find.
    BaseRoomState& state = m_RoomStates.find(character->m_RoomID)->second;
    if (character->m_Offer.m_Kind != BAR_OFFER_NONE)
    {
        if (character->m_Behavior != 0xffffffff)
            pub::GF::CharacterBehaviorDestroy(&character->m_Behavior);
        pub::GF::CharacterSetBehavior(character->m_CharacterID, 0xffffffff);
        character->m_Behavior = 0xffffffff;
    }
    unsigned int characterID = character->m_CharacterID;
    pub::GF::CharacterDestroy(&characterID);
    state.m_Characters.erase(character);
}

// FUN_06eac2f0 (06eac2f0-06eac4ca).
void BarScene::Release(std::vector<RTCScriptRole> const* keepRoles)
{
    bool keepFirst = false;
    if (keepRoles != nullptr && keepRoles->begin() != keepRoles->end())
    {
        // Retail dereferences Characters' begin without an empty test; the compare is a
        // case-sensitive inline strcmp.
        BarCharacterList::iterator first = *m_Characters.begin();
        for (std::vector<RTCScriptRole>::const_iterator keep = keepRoles->begin();
             keep != keepRoles->end(); ++keep)
        {
            if (strcmp(first->m_Role.data, keep->role.data) == 0)
            {
                keepFirst = true;
                break;
            }
        }
    }

    // The first character loses the scene's behavior.
    if (m_Characters.begin() != m_Characters.end() && !keepFirst)
    {
        BarCharacter& first = **m_Characters.begin();
        if (first.m_Behavior != 0xffffffff)
            pub::GF::CharacterBehaviorDestroy(&first.m_Behavior);
        pub::GF::CharacterSetBehavior(first.m_CharacterID, 0xffffffff);
        first.m_Behavior = 0xffffffff;
    }

    for (std::vector<BarCharacterList::iterator>::iterator it = m_Characters.begin();
         it != m_Characters.end(); ++it)
        m_Base->RemoveBarCharacter(m_SceneID, *it, keepRoles);
    m_Characters.clear();

    // A missing room gives null, which the lock loop below dereferences without a test
    // (as retail).
    std::map<unsigned int, BaseRoomState>::iterator room = m_Base->m_RoomStates.find(m_RoomID);
    BaseRoomState* state = room != m_Base->m_RoomStates.end() ? &room->second : nullptr;

    for (std::vector<int>::iterator placement = m_Placements.begin();
         placement != m_Placements.end(); ++placement)
    {
        for (std::list<BarPlacementLock>::iterator lock = state->m_Locks.begin();
             lock != state->m_Locks.end(); ++lock)
        {
            if (lock->playerID == m_PlayerID && lock->placement == *placement)
            {
                if (--lock->count == 0)
                    state->m_Locks.erase(lock);
                break;
            }
        }
    }
    m_Placements.clear();
}

// FUN_06ea9640 (06ea9640-06ea9f35).
int CContentBase::CreateBarScene(CharacterEncounter const* script, unsigned int playerID,
                                 unsigned int controllerID)
{
    int const sceneID = g_BarSceneNextID++;                                  // DAT_06fce2f8

    BarScene scene;
    scene.m_Base = this;
    scene.m_SceneID = sceneID;
    scene.m_PlayerID = playerID;
    scene.m_RoomID = script->m_LocationID;
    g_BarSceneBases.insert(std::pair<int const, CContentBase*>(sceneID, this));

    CharacterBehaviorDescription behavior;                                  // FUN_06eac990
    behavior.autoplay = (unsigned char)script->m_Autoplay;
    behavior.locationID = (int)script->m_LocationID;
    behavior.rtcID = script->m_SequenceID;
    behavior.genericScript = 0;
    behavior.bindSingleCharacter = 0;
    behavior.applySpatial = 1;

    // greet..offer (1, 0, 2, 3) paired with 0, then decision 1, accept 2, decline 3 --
    // seven inlined copies of FUN_06f01ab0 in retail.
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_WALKUP), SCRIPT_ENTRY_PLAIN);            // FUN_06ed4470
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_GREET), SCRIPT_ENTRY_PLAIN);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_ACTION), SCRIPT_ENTRY_PLAIN);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_OFFER), SCRIPT_ENTRY_PLAIN);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_DECISION), SCRIPT_ENTRY_OFFER);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_ACCEPT), SCRIPT_ENTRY_ACCEPT);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_DECLINE), SCRIPT_ENTRY_DECLINE);

    behavior.startRoomLocationID = script->m_StartRoomLocationID;
    behavior.idArrayCount = 0;
    behavior.relocateLocationID = script->m_RelocateLocationID;
    behavior.nameFmtStr.BeginMadLib((unsigned int)script->m_MissionTextID);
    behavior.nameFmtStr.EndMadLib();
    // Only the offer text pointer is tested.
    behavior.dialogType = script->FindActionText(ENCOUNTER_ACTION_OFFER) != nullptr ? DIALOG_MISSION : DIALOG_STORY;
    behavior.filter = playerID;
    behavior.offerID = controllerID;
    behavior.offerKind = pub::Controller::MISSION_OFFER_CONTROLLER;

    BaseRoomState* roomState =
        &m_RoomStates.insert(std::pair<unsigned int const, BaseRoomState>(script->m_LocationID,
                                                                         BaseRoomState()))
             .first->second;

    scene.m_Placements.reserve(script->m_ReservedSpots.size());
    for (std::vector<int>::const_iterator spot = script->m_ReservedSpots.begin();
         spot != script->m_ReservedSpots.end(); ++spot)
    {
        roomState->AddLock(playerID, *spot);                                // FUN_06eac1c0
        scene.m_Placements.push_back(*spot);                                  // FUN_06eb5770
    }

    int const roleCount = (int)script->m_Roles.size();
    for (int index = roleCount - 1; index >= 0; --index)
    {
        RTCScriptRole const* role = &script->m_Roles[index];
        BarCharacterList::iterator character;
        bool found = false;
        // FindCharacter is inlined in retail.
        if (role->role.length != 0)
            found = roomState->FindCharacter(&role->role, playerID, &character);

        if (found)
        {
            ++character->m_UseCount;
            behavior.stringArray[index] = character->m_Role.data;
            behavior.idArray[index] = character->m_CharacterID;
        }
        else
        {
            // The description from the role's specific NPC record.
            BarCharacterDesc desc;                                         // FUN_06ea7bf0 inlined
            NpcCharacterDesc const* npc = role->character;
            desc.playerID = playerID;
            desc.individualName = npc->m_IndividualName;
            desc.affiliation = npc->m_Affiliation;
            desc.appearance.m_PartIDs[0] = npc->m_Appearance.m_PartIDs[0];
            desc.appearance.m_PartIDs[1] = npc->m_Appearance.m_PartIDs[1];
            desc.appearance.m_PartIDs[2] = npc->m_Appearance.m_PartIDs[2];
            desc.appearance.m_PartIDs[3] = npc->m_Appearance.m_PartIDs[3];
            desc.appearance.m_AccessoryCount = npc->m_Appearance.m_AccessoryCount;
            for (int accessory = 0;
                 accessory < (int)desc.appearance.m_AccessoryCount; ++accessory)
            {
                desc.appearance.m_AccessoryIDs[accessory] = npc->m_Appearance.m_AccessoryIDs[accessory];
            }
            desc.roomID = script->m_LocationID;
            desc.voice = npc->m_Voice;
            desc.placement = role->spot;
            desc.role = role->role.data;                                    // FUN_06ead6c0
            desc.fidget = role->fidget.c_str();                             // FUN_06ead640

            // AddBarCharacter (FUN_06ea9340) inlined, via operator[] here.
            BarCharacter newCharacter;
            newCharacter.Create(&desc);                                     // FUN_06ea7d20
            behavior.stringArray[index] = role->role.data;
            behavior.idArray[index] = newCharacter.m_CharacterID;
            BaseRoomState& state = m_RoomStates[script->m_LocationID];
            state.m_Characters.push_front(newCharacter);
            character = state.m_Characters.begin();
        }

        ++behavior.idArrayCount;
        if (index == 0)
        {
            // The scene's behavior goes to the first role's character, whose offer is
            // dropped.
            unsigned long const handle = pub::GF::CharacterBehaviorCreate(behavior);
            character->m_Offer = BarOffer();
            character->SetBehavior(handle);                                 // FUN_06ea7ce0 inlined
        }
        else if (character->m_Offer.m_Kind == BAR_OFFER_NONE)
        {
            character->SetBehavior(0xffffffff);                             // FUN_06ea7ce0 inlined
        }
        scene.m_Characters.insert(scene.m_Characters.begin(), character);
    }

    m_BarScenes.push_back(scene);
    return sceneID;
}

// FUN_06ea9fc0 (06ea9fc0-06eaa0e7).
void CContentBase::RemoveBarScene(int sceneID, std::vector<RTCScriptRole> const* keepRoles)
{
    for (std::list<BarScene>::iterator scene = m_BarScenes.begin(); scene != m_BarScenes.end();
         ++scene)
    {
        if (scene->m_SceneID == sceneID)
        {
            scene->Release(keepRoles);          // FUN_06eac2f0
            m_BarScenes.erase(scene);
            break;
        }
    }
    g_BarSceneBases.erase(sceneID);
}

// FUN_06ea95e0 (06ea95e0-06ea9639).
bool CContentBase::FindBarCharacter(BarCharacterList::iterator* outCharacter,
                                    BaseRoomState** outRoomState, unsigned int characterID)
{
    for (std::map<unsigned int, BaseRoomState>::iterator state = m_RoomStates.begin();
         state != m_RoomStates.end(); ++state)
    {
        for (BarCharacterList::iterator it = state->second.m_Characters.begin();
             it != state->second.m_Characters.end(); ++it)
        {
            if (it->m_CharacterID == characterID)
            {
                *outCharacter = it;
                *outRoomState = &state->second;
                return true;
            }
        }
    }
    return false;
}

// FUN_06ea8370 (06ea8370-06ea8ca9).
void BaseNpc::ChooseOffer(BarOffer* out, CContentPlayerState* player) const
{
    out->m_Kind = BAR_OFFER_NONE;
    std::vector<BarOfferChoice> choices;
    choices.reserve(5);

    // A mission when the game mode allows mission_type (the MP flag is tested outside
    // single player, the SP flag inside it).
    bool missionsEnabled;
    if (!pub::SinglePlayer() && g_BaseMissionTypesInMultiplayer)
        missionsEnabled = true;
    else
        missionsEnabled = pub::SinglePlayer() && g_BaseMissionTypesInSinglePlayer;
    if (missionsEnabled && !m_Missions.empty())
    {
        BarOfferChoice choice;
        choice.kind = BAR_OFFER_MISSION;
        choice.weight = 30.0f;
        choices.push_back(choice);
    }

    float feeling = 0.0f;
    int reputation = player->GetReputation();
    pub::Reputation::GetReputation(reputation, m_Desc.m_Affiliation, feeling);

    for (std::vector<BaseNpcBribe>::const_iterator it = m_Bribes.begin(); it != m_Bribes.end(); ++it)
    {
        if (!it->IsOffered(player))
            continue;

        BarOfferChoice choice;
        choice.kind = BAR_OFFER_BRIBE;
        choice.weight = 20.0f;
        choices.push_back(choice);
        break;
    }

    for (std::vector<BaseNpcKnow>::const_iterator it = m_Knows.begin(); it != m_Knows.end(); ++it)
    {
        if (!it->IsOffered(player, feeling))
            continue;

        BarOfferChoice choice;
        choice.kind = BAR_OFFER_KNOW;
        choice.weight = 15.0f;
        choices.push_back(choice);
        break;
    }

    unsigned int bestRumor = 0;
    for (std::vector<BaseNpcRumor>::const_iterator it = m_Rumors.begin(); it != m_Rumors.end(); ++it)
    {
        unsigned int weight = (unsigned int)it->GetWeight(player, feeling);
        if (weight > bestRumor)
            bestRumor = weight;
    }
    if (bestRumor != 0)
    {
        BarOfferChoice choice;
        choice.kind = BAR_OFFER_RUMOR;
        choice.weight = (float)(int)bestRumor;
        choices.insert(choices.end(), 1, choice);                  // FUN_06f96770
    }

    if (choices.empty())
        return;

    // The weights are all positive and the pick is below their sum, so an element is always
    // found; retail would read *end() otherwise.
    std::vector<BarOfferChoice>::const_iterator chosen = PickWeighted(choices);
    if (chosen == choices.end())
        return;

    switch (chosen->kind)
    {
    case BAR_OFFER_MISSION:
    {
        std::vector<BaseNpcMission>::const_iterator mission = PickRandom(m_Missions);
        unsigned int playerID = player->GetPlayerID();
        // The original leaves this unset when the query fails; here it starts at 0 (no offer).
        unsigned int shipID = 0;
        pub::Player::GetShipID(playerID, shipID);
        if (mission == m_Missions.end() || shipID == 0)
            break;

        BarMissionOfferData offerData;
        if (CreateBarMissionOffer(&*mission, player, player->GetBaseRecord()->m_BaseID,
                                  m_Desc.m_Affiliation, &offerData))                 // FUN_06f041c0
        {
            out->m_Kind = BAR_OFFER_MISSION;
            out->object = new CBarMissionOffer(&offerData);
        }
        else
        {
            // Retail does not test the loader (FUN_06f4d220 stores 0 only when new fails).
            offerData.loader->ReleaseMission(offerData.mission);
            offerData.loader->Release();
        }
        break;
    }
    case BAR_OFFER_BRIBE:
    {
        // A random offered bribe of a local copy (not offered ones are erased and the pick
        // repeats).
        std::vector<BaseNpcBribe> candidates(m_Bribes);
        std::vector<BaseNpcBribe>::const_iterator pick = PickRandom(candidates);
        while (!pick->IsOffered(player))
        {
            candidates.erase(candidates.begin() + (pick - candidates.cbegin()));
            pick = PickRandom(candidates);
        }

        CBarBribeOffer* bribe = new CBarBribeOffer;
        out->object = bribe;
        bribe->m_Discount = GetFeelingShortfall(player->GetReputation(), pick->m_Group, 0.6f);
        // 10.0 = DAT_06fb4438.
        double const cost = (double)(unsigned int)pick->m_Cost;
        bribe->m_Price = (int)(cost * bribe->m_Discount * 10.0);
        bribe->m_Price = (int)RoundRmMoney((unsigned int)bribe->m_Price); // FUN_06f35b50
        bribe->m_Group = pick->m_Group;
        bribe->m_TextIDs = pick->m_TextIDs;
        GetFactionHostileGroups(bribe->m_Group, bribe->m_IDs, 3);
        out->m_Kind = BAR_OFFER_BRIBE;
        break;
    }
    case BAR_OFFER_KNOW:
    {
        // The same repeat-until-offered pick over a copy of Knows, then the first element of
        // Knows bitwise equal to it.
        std::vector<BaseNpcKnow> candidates(m_Knows);
        std::vector<BaseNpcKnow>::const_iterator pick = PickRandom(candidates);
        while (!pick->IsOffered(player, feeling))
        {
            candidates.erase(candidates.begin() + (pick - candidates.cbegin()));
            pick = PickRandom(candidates);
        }
        std::vector<BaseNpcKnow>::const_iterator match = m_Knows.begin();
        for (; match != m_Knows.end(); ++match)
        {
            if (memcmp(&*match, &*pick, sizeof(BaseNpcKnow)) == 0)
                break;
        }
        // The scan's pointer as is (end() when nothing matched; the pick is a copy of a
        // Knows element, so a match always exists).
        out->know = m_Knows.data() + (match - m_Knows.begin());
        out->m_Kind = BAR_OFFER_KNOW;
        break;
    }
    case BAR_OFFER_RUMOR:
    {
        std::vector<BarRumorChoice> rumorChoices;
        rumorChoices.reserve(m_Rumors.size());                         // FUN_06ef7860
        for (std::vector<BaseNpcRumor>::const_iterator it = m_Rumors.begin(); it != m_Rumors.end();
             ++it)
        {
            int weight = it->GetWeight(player, feeling);
            if (weight == 0)
                continue;

            BarRumorChoice choice;
            choice.rumor = &*it;
            choice.weight = (float)(double)(unsigned int)weight;
            rumorChoices.insert(rumorChoices.end(), choice);    // FUN_06f537a0
        }
        std::vector<BarRumorChoice>::const_iterator rumor = PickWeighted(rumorChoices);
        out->rumor = (rumor != rumorChoices.end()) ? rumor->rumor : nullptr;
        out->m_Kind = BAR_OFFER_RUMOR;
        break;
    }
    default:
        break;
    }
}
