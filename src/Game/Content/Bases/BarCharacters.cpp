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
        int Kind;
        float Weight;
    };

    // {rumor, weight} of FUN_06ea8370 case 3 (8 bytes).
    struct BarRumorChoice
    {
        BaseNpcRumor const* Rumor;
        float Weight;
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
            sum += it->Weight;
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
            running += it->Weight;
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
    if ((Kind == BAR_OFFER_MISSION || Kind == BAR_OFFER_BRIBE) && Object != nullptr)
        Object->Release();
}

BarOffer::BarOffer(BarOffer const& other)
    : Kind(other.Kind), Object(other.Object)
{
    if ((Kind == BAR_OFFER_MISSION || Kind == BAR_OFFER_BRIBE) && Object != nullptr)
        Object->AddRef();
}

// FUN_06ea8cd0 (06ea8cd0-06ea8d39). No self-assignment test in retail.
BarOffer& BarOffer::operator=(BarOffer const& other)
{
    ReleaseObject();
    Object = nullptr;
    Kind = BAR_OFFER_NONE;
    Kind = other.Kind;
    Object = other.Object;
    if ((Kind == BAR_OFFER_MISSION || Kind == BAR_OFFER_BRIBE) && Object != nullptr)
        Object->AddRef();
    return *this;
}

// 06ea874e-06ea8773 with FUN_06eb2060 (06eb2060-06eb20c3).
CBarMissionOffer::CBarMissionOffer(BarMissionOfferData const* inData)
{
    m_Data.Loader = inData->Loader;
    m_Data.Mission = inData->Mission;
    m_Data.Type = inData->Type.Data;
}

// FUN_06ea7b90 (06ea7b90-06ea7bef).
CBarMissionOffer::~CBarMissionOffer()
{
    if (m_Data.Loader != nullptr)
    {
        m_Data.Loader->ReleaseMission(m_Data.Mission);
        m_Data.Loader->Release();
        m_Data.Loader = nullptr;
    }
}

// FUN_06ea7c30 (06ea7c30-06ea7c78).
BarOffer::~BarOffer()
{
    ReleaseObject();
    Object = nullptr;
    Kind = BAR_OFFER_NONE;
}

// FUN_06ea7bf0 (06ea7bf0-06ea7c28).
BarCharacterDesc::BarCharacterDesc()
{
    PlayerID = 0;
    Appearance.PartIDs[0] = 0;
    Appearance.PartIDs[1] = 0;
    Appearance.PartIDs[2] = 0;
    Appearance.PartIDs[3] = 0;
    Appearance.AccessoryCount = 0;
    Placement = -1;
    Role.Clear();
    Fidget.Clear();
    Nickname.Clear();
}

// FUN_06ea9340 06ea9361-06ea93af.
BarCharacter::BarCharacter()
    : UseCount(1), Behavior(0xffffffff), CharacterID(0), RoomID(0), Affiliation(NO_AFFILIATION),
      Placement(-1), PlayerID(0), Gender(-1), Voice(0), TalkCount(0)
{
    Role.Clear();
    Nickname.Clear();
    ++g_BarCharacterCount;
}

// FUN_06eb15b0 (the list node construct): member-wise; the copy counts like the ctor.
BarCharacter::BarCharacter(BarCharacter const& other)
    : UseCount(other.UseCount), Behavior(other.Behavior), Field_0x08(other.Field_0x08),
      CharacterID(other.CharacterID), RoomID(other.RoomID), Affiliation(other.Affiliation),
      Placement(other.Placement), Role(other.Role), PlayerID(other.PlayerID),
      Gender(other.Gender), Voice(other.Voice), Nickname(other.Nickname),
      TalkCount(other.TalkCount), Offer(other.Offer)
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
    character.RoomID = desc->RoomID;
    character.Cost.PartIDs[0] = desc->Appearance.PartIDs[0];
    character.Cost.PartIDs[1] = desc->Appearance.PartIDs[1];
    character.Cost.PartIDs[2] = desc->Appearance.PartIDs[2];
    character.Cost.PartIDs[3] = desc->Appearance.PartIDs[3];
    character.Cost.AccessoryCount = desc->Appearance.AccessoryCount;
    for (int index = 0; index < (int)desc->Appearance.AccessoryCount; ++index)
        character.Cost.AccessoryIDs[index] = desc->Appearance.AccessoryIDs[index];
    character.FactionID = 0xffffffff;
    character.BehaviorID = 0xffffffff;

    pub::GF::GetCostumeSkeletonGender(character.Cost, Gender);

    character.NameIDs = (unsigned int)desc->IndividualName;
    character.FactionID = desc->Affiliation;

    if (desc->Fidget.Length == 0)
    {
        // Retail puts the posture in the Desc argument's stack slot and ignores the call's
        // result: a failed lookup leaves the pointer bits.
        unsigned long posture = (unsigned long)reinterpret_cast<uintptr_t>(desc);
        pub::GF::GetCharacterPlacementPosture(desc->RoomID, desc->Placement, posture);
        character.Script = PickFidgetScript(Gender, (int)posture);
    }
    else
    {
        character.Script = desc->Fidget.Data;
    }

    character.BehaviorID = 0xffffffff;
    if (desc->Placement != -1)
        character.Location = pub::GF::GetCharacterPlacementName(desc->RoomID, desc->Placement);
    else
        character.Location = nullptr;
    character.VoiceID = desc->Voice;
    character.Filter = desc->PlayerID;
    CharacterID = pub::GF::CharacterCreate(character);

    PlayerID = desc->PlayerID;
    Affiliation = desc->Affiliation;
    RoomID = desc->RoomID;
    Placement = desc->Placement;
    Role = desc->Role.Data;
    Nickname = desc->Nickname;
    Voice = desc->Voice;
}

// FUN_06ea7ce0 (06ea7ce0-06ea7d11).
void BarCharacter::SetBehavior(unsigned long newBehavior)
{
    if (Behavior != 0xffffffff)
        pub::GF::CharacterBehaviorDestroy(&Behavior);
    pub::GF::CharacterSetBehavior(CharacterID, newBehavior);
    Behavior = newBehavior;
}

// FUN_06ea7ef0 (06ea7ef0-06ea7f59).
void BarCharacter::SetOffer(BarOffer const* newOffer)
{
    Offer = *newOffer;
}

// FUN_06ea8d50 (06ea8d50-06ea8f75, RET 8). Kind 3 (rumor) and 0 return true untouched.
bool BarOffer::Accept(CContentPlayerState* state, BarCharacter* character)
{
    switch (Kind)
    {
    case BAR_OFFER_KNOW:
    {
        // Retail reads the cash into the State argument slot; the compare is unsigned.
        int cash = (int)reinterpret_cast<intptr_t>(state);
        pub::Player::InspectCash(state->GetPlayerID(), cash);
        if ((unsigned int)cash < (unsigned int)Know->Price)
            return false;
        pub::Player::AdjustCash(state->GetPlayerID(), -Know->Price);
        state->AddRumor((unsigned int)Know->InfoIDs);       // FUN_06f48db0
        return true;
    }

    case BAR_OFFER_MISSION:
    {
        // Retail builds a zeroed FmtStr local and never uses it.
        CBarMissionOffer* missionOffer = static_cast<CBarMissionOffer*>(Object);
        BarMissionOfferData const* data = &missionOffer->GetData();
        FmtStr unused;
        FindContentPlayerState(state->GetPlayerID());                            // result unused
        if (state->GetGroupLiveMission() == 0)                               // FUN_06f487d0
        {
            unsigned int controller = pub::Controller::Create(
                "content.dll", data->Type.Data, data->Mission, pub::Controller::ABOVE_NORMAL);
            state->JoinMissionAsGroup(controller, state->GetBaseRecord()->GetBaseID(),
                                      &character->Nickname, false, 0);     // FUN_06f488b0
            pub::Controller::MissionResponseMessage msg;
            msg.OfferID = controller;
            msg.Kind = pub::Controller::MISSION_OFFER_CONTROLLER;
            msg.Accepted = true;
            msg.PlayerID = state->GetPlayerID();
            pub::Controller::_SendMessage(controller, pub::Controller::Message::MISSION_RESPONSE, &msg);
        }
        return true;
    }

    case BAR_OFFER_BRIBE:
    {
        // Retail reads the cash into the Character argument slot.
        CBarBribeOffer* bribe = static_cast<CBarBribeOffer*>(Object);
        int cash = (int)reinterpret_cast<intptr_t>(character);
        pub::Player::InspectCash(state->GetPlayerID(), cash);
        if ((unsigned int)cash < (unsigned int)bribe->Price)
            return false;
        pub::Player::AdjustCash(state->GetPlayerID(), -bribe->Price);
        ApplyFactionReputationChange(state->GetReputation(), bribe->Discount, bribe->Group,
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
    for (std::list<BarPlacementLock>::const_iterator it = Locks.begin(); it != Locks.end(); ++it)
    {
        if (it->PlayerID == playerID && it->Placement == placement)
            return true;
    }
    return false;
}

// FUN_06eac190 (06eac190-06eac1bb).
bool BaseRoomState::HasCharacter(unsigned int playerID, int placement) const
{
    for (BarCharacterList::const_iterator it = Characters.begin(); it != Characters.end(); ++it)
    {
        if (it->PlayerID == playerID && it->Placement == placement)
            return true;
    }
    return false;
}

// FUN_06eac1c0 (06eac1c0-06eac23d).
void BaseRoomState::AddLock(unsigned int playerID, int placement)
{
    for (std::list<BarPlacementLock>::iterator it = Locks.begin(); it != Locks.end(); ++it)
    {
        if (it->PlayerID == playerID && it->Placement == placement)
        {
            ++it->Count;
            return;
        }
    }
    BarPlacementLock lock;
    lock.PlayerID = playerID;
    lock.Placement = placement;
    lock.Count = 1;
    Locks.push_back(lock);
}

// FUN_06eac240 (06eac240-06eac293).
bool BaseRoomState::FindCharacter(FixedString<32> const* role, unsigned int playerID,
                                   BarCharacterList::iterator* outCharacter)
{
    for (BarCharacterList::iterator it = Characters.begin(); it != Characters.end(); ++it)
    {
        if (_stricmp(role->Data, it->Role.Data) == 0 && playerID == it->PlayerID)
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
    for (BarCharacterList::const_iterator it = Characters.begin(); it != Characters.end(); ++it)
    {
        if (it->PlayerID == playerID)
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
        m_RoomStates.insert(std::pair<unsigned int const, BaseRoomState>(desc->RoomID,
                                                                        BaseRoomState())).first;
    state->second.Characters.push_front(character);
    return state->second.Characters.begin();
}

// FUN_06ea94c0 (06ea94c0-06ea95d9).
void CContentBase::RemoveBarCharacter(int /*Unused*/, BarCharacterList::iterator character,
                                      std::vector<RTCScriptRole> const* keepRoles)
{
    if (--character->UseCount != 0)
        return;

    if (keepRoles != nullptr)
    {
        // Case-sensitive (inline strcmp in retail).
        for (std::vector<RTCScriptRole>::const_iterator keep = keepRoles->begin();
             keep != keepRoles->end(); ++keep)
        {
            if (strcmp(keep->Role.Data, character->Role.Data) == 0)
                return;
        }
    }

    // Retail does not test the find.
    BaseRoomState& state = m_RoomStates.find(character->RoomID)->second;
    if (character->Offer.Kind != BAR_OFFER_NONE)
    {
        if (character->Behavior != 0xffffffff)
            pub::GF::CharacterBehaviorDestroy(&character->Behavior);
        pub::GF::CharacterSetBehavior(character->CharacterID, 0xffffffff);
        character->Behavior = 0xffffffff;
    }
    unsigned int characterID = character->CharacterID;
    pub::GF::CharacterDestroy(&characterID);
    state.Characters.erase(character);
}

// FUN_06eac2f0 (06eac2f0-06eac4ca).
void BarScene::Release(std::vector<RTCScriptRole> const* keepRoles)
{
    bool keepFirst = false;
    if (keepRoles != nullptr && keepRoles->begin() != keepRoles->end())
    {
        // Retail dereferences Characters' begin without an empty test; the compare is a
        // case-sensitive inline strcmp.
        BarCharacterList::iterator first = *Characters.begin();
        for (std::vector<RTCScriptRole>::const_iterator keep = keepRoles->begin();
             keep != keepRoles->end(); ++keep)
        {
            if (strcmp(first->Role.Data, keep->Role.Data) == 0)
            {
                keepFirst = true;
                break;
            }
        }
    }

    // The first character loses the scene's behavior.
    if (Characters.begin() != Characters.end() && !keepFirst)
    {
        BarCharacter& first = **Characters.begin();
        if (first.Behavior != 0xffffffff)
            pub::GF::CharacterBehaviorDestroy(&first.Behavior);
        pub::GF::CharacterSetBehavior(first.CharacterID, 0xffffffff);
        first.Behavior = 0xffffffff;
    }

    for (std::vector<BarCharacterList::iterator>::iterator it = Characters.begin();
         it != Characters.end(); ++it)
        Base->RemoveBarCharacter(SceneID, *it, keepRoles);
    Characters.clear();

    // A missing room gives null, which the lock loop below dereferences without a test
    // (as retail).
    BaseRoomState* state = Base->FindRoomState(&RoomID);

    for (std::vector<int>::iterator placement = Placements.begin();
         placement != Placements.end(); ++placement)
    {
        for (std::list<BarPlacementLock>::iterator lock = state->Locks.begin();
             lock != state->Locks.end(); ++lock)
        {
            if (lock->PlayerID == PlayerID && lock->Placement == *placement)
            {
                if (--lock->Count == 0)
                    state->Locks.erase(lock);
                break;
            }
        }
    }
    Placements.clear();
}

// FUN_06ea9640 (06ea9640-06ea9f35).
int CContentBase::CreateBarScene(CharacterEncounter const* script, unsigned int playerID,
                                 unsigned int controllerID)
{
    int const sceneID = g_BarSceneNextID++;                                  // DAT_06fce2f8

    BarScene scene;
    scene.Base = this;
    scene.SceneID = sceneID;
    scene.PlayerID = playerID;
    scene.RoomID = script->LocationID;
    g_BarSceneBases.insert(std::pair<int const, CContentBase*>(sceneID, this));

    CharacterBehaviorDescription behavior;                                  // FUN_06eac990
    behavior.Autoplay = (unsigned char)script->Autoplay;
    behavior.LocationID = (int)script->LocationID;
    behavior.RtcID = script->SequenceID;
    behavior.GenericScript = 0;
    behavior.BindSingleCharacter = 0;
    behavior.ApplySpatial = 1;

    // greet..offer (1, 0, 2, 3) paired with 0, then decision 1, accept 2, decline 3 --
    // seven inlined copies of FUN_06f01ab0 in retail.
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_WALKUP), SCRIPT_ENTRY_PLAIN);            // FUN_06ed4470
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_GREET), SCRIPT_ENTRY_PLAIN);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_ACTION), SCRIPT_ENTRY_PLAIN);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_OFFER), SCRIPT_ENTRY_PLAIN);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_DECISION), SCRIPT_ENTRY_OFFER);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_ACCEPT), SCRIPT_ENTRY_ACCEPT);
    behavior.AppendText(script->FindActionText(ENCOUNTER_ACTION_DECLINE), SCRIPT_ENTRY_DECLINE);

    behavior.StartRoomLocationID = script->StartRoomLocationID;
    behavior.IDArrayCount = 0;
    behavior.RelocateLocationID = script->RelocateLocationID;
    behavior.NameFmtStr.BeginMadLib((unsigned int)script->MissionTextID);
    behavior.NameFmtStr.EndMadLib();
    // Only the offer text pointer is tested.
    behavior.DialogType = script->FindActionText(ENCOUNTER_ACTION_OFFER) != nullptr ? DIALOG_MISSION : DIALOG_STORY;
    behavior.Filter = playerID;
    behavior.OfferID = controllerID;
    behavior.OfferKind = pub::Controller::MISSION_OFFER_CONTROLLER;

    BaseRoomState* roomState =
        &m_RoomStates.insert(std::pair<unsigned int const, BaseRoomState>(script->LocationID,
                                                                         BaseRoomState()))
             .first->second;

    scene.Placements.reserve(script->ReservedSpots.size());
    for (std::vector<int>::const_iterator spot = script->ReservedSpots.begin();
         spot != script->ReservedSpots.end(); ++spot)
    {
        roomState->AddLock(playerID, *spot);                                // FUN_06eac1c0
        scene.Placements.push_back(*spot);                                  // FUN_06eb5770
    }

    int const roleCount = (int)script->Roles.size();
    for (int index = roleCount - 1; index >= 0; --index)
    {
        RTCScriptRole const* role = &script->Roles[index];
        BarCharacterList::iterator character;
        bool found = false;
        // FindCharacter is inlined in retail.
        if (role->Role.Length != 0)
            found = roomState->FindCharacter(&role->Role, playerID, &character);

        if (found)
        {
            ++character->UseCount;
            behavior.StringArray[index] = character->Role.Data;
            behavior.IDArray[index] = character->CharacterID;
        }
        else
        {
            // The description from the role's specific NPC record.
            BarCharacterDesc desc;                                         // FUN_06ea7bf0 inlined
            NpcCharacterDesc const* npc = role->Character;
            desc.PlayerID = playerID;
            desc.IndividualName = npc->IndividualName;
            desc.Affiliation = npc->Affiliation;
            desc.Appearance.PartIDs[0] = npc->Appearance.PartIDs[0];
            desc.Appearance.PartIDs[1] = npc->Appearance.PartIDs[1];
            desc.Appearance.PartIDs[2] = npc->Appearance.PartIDs[2];
            desc.Appearance.PartIDs[3] = npc->Appearance.PartIDs[3];
            desc.Appearance.AccessoryCount = npc->Appearance.AccessoryCount;
            for (int accessory = 0;
                 accessory < (int)desc.Appearance.AccessoryCount; ++accessory)
            {
                desc.Appearance.AccessoryIDs[accessory] = npc->Appearance.AccessoryIDs[accessory];
            }
            desc.RoomID = script->LocationID;
            desc.Voice = npc->Voice;
            desc.Placement = role->Spot;
            desc.Role = role->Role.Data;                                    // FUN_06ead6c0
            desc.Fidget = role->Fidget.c_str();                             // FUN_06ead640

            // AddBarCharacter (FUN_06ea9340) inlined, via operator[] here.
            BarCharacter newCharacter;
            newCharacter.Create(&desc);                                     // FUN_06ea7d20
            behavior.StringArray[index] = role->Role.Data;
            behavior.IDArray[index] = newCharacter.CharacterID;
            BaseRoomState& state = m_RoomStates[script->LocationID];
            state.Characters.push_front(newCharacter);
            character = state.Characters.begin();
        }

        ++behavior.IDArrayCount;
        if (index == 0)
        {
            // The scene's behavior goes to the first role's character, whose offer is
            // dropped.
            unsigned long const handle = pub::GF::CharacterBehaviorCreate(behavior);
            character->Offer = BarOffer();
            character->SetBehavior(handle);                                 // FUN_06ea7ce0 inlined
        }
        else if (character->Offer.Kind == BAR_OFFER_NONE)
        {
            character->SetBehavior(0xffffffff);                             // FUN_06ea7ce0 inlined
        }
        scene.Characters.insert(scene.Characters.begin(), character);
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
        if (scene->SceneID == sceneID)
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
        for (BarCharacterList::iterator it = state->second.Characters.begin();
             it != state->second.Characters.end(); ++it)
        {
            if (it->CharacterID == characterID)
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
    out->Kind = BAR_OFFER_NONE;
    std::vector<BarOfferChoice> choices;
    choices.reserve(5);

    // A mission when the game mode allows mission_type (the MP flag is tested outside
    // single player, the SP flag inside it).
    bool missionsEnabled;
    if (!pub::SinglePlayer() && g_BaseMissionTypesInMultiplayer)
        missionsEnabled = true;
    else
        missionsEnabled = pub::SinglePlayer() && g_BaseMissionTypesInSinglePlayer;
    if (missionsEnabled && !Missions.empty())
    {
        BarOfferChoice choice;
        choice.Kind = BAR_OFFER_MISSION;
        choice.Weight = 30.0f;
        choices.push_back(choice);
    }

    float feeling = 0.0f;
    int reputation = player->GetReputation();
    pub::Reputation::GetReputation(reputation, Desc.Affiliation, feeling);

    for (std::vector<BaseNpcBribe>::const_iterator it = Bribes.begin(); it != Bribes.end(); ++it)
    {
        if (!it->IsOffered(player))
            continue;

        BarOfferChoice choice;
        choice.Kind = BAR_OFFER_BRIBE;
        choice.Weight = 20.0f;
        choices.push_back(choice);
        break;
    }

    for (std::vector<BaseNpcKnow>::const_iterator it = Knows.begin(); it != Knows.end(); ++it)
    {
        if (!it->IsOffered(player, feeling))
            continue;

        BarOfferChoice choice;
        choice.Kind = BAR_OFFER_KNOW;
        choice.Weight = 15.0f;
        choices.push_back(choice);
        break;
    }

    unsigned int bestRumor = 0;
    for (std::vector<BaseNpcRumor>::const_iterator it = Rumors.begin(); it != Rumors.end(); ++it)
    {
        unsigned int weight = (unsigned int)it->GetWeight(player, feeling);
        if (weight > bestRumor)
            bestRumor = weight;
    }
    if (bestRumor != 0)
    {
        BarOfferChoice choice;
        choice.Kind = BAR_OFFER_RUMOR;
        choice.Weight = (float)(int)bestRumor;
        choices.insert(choices.end(), 1, choice);                  // FUN_06f96770
    }

    if (choices.empty())
        return;

    // The weights are all positive and the pick is below their sum, so an element is always
    // found; retail would read *end() otherwise.
    std::vector<BarOfferChoice>::const_iterator chosen = PickWeighted(choices);
    if (chosen == choices.end())
        return;

    switch (chosen->Kind)
    {
    case BAR_OFFER_MISSION:
    {
        std::vector<BaseNpcMission>::const_iterator mission = PickRandom(Missions);
        unsigned int playerID = player->GetPlayerID();
        // The original leaves this unset when the query fails; here it starts at 0 (no offer).
        unsigned int shipID = 0;
        pub::Player::GetShipID(playerID, shipID);
        if (mission == Missions.end() || shipID == 0)
            break;

        BarMissionOfferData offerData;
        if (CreateBarMissionOffer(&*mission, player, player->GetBaseRecord()->GetBaseID(),
                                  Desc.Affiliation, &offerData))                 // FUN_06f041c0
        {
            out->Kind = BAR_OFFER_MISSION;
            out->Object = new CBarMissionOffer(&offerData);
        }
        else
        {
            // Retail does not test the loader (FUN_06f4d220 stores 0 only when new fails).
            offerData.Loader->ReleaseMission(offerData.Mission);
            offerData.Loader->Release();
        }
        break;
    }
    case BAR_OFFER_BRIBE:
    {
        // A random offered bribe of a local copy (not offered ones are erased and the pick
        // repeats).
        std::vector<BaseNpcBribe> candidates(Bribes);
        std::vector<BaseNpcBribe>::const_iterator pick = PickRandom(candidates);
        while (!pick->IsOffered(player))
        {
            candidates.erase(candidates.begin() + (pick - candidates.cbegin()));
            pick = PickRandom(candidates);
        }

        CBarBribeOffer* bribe = new CBarBribeOffer;
        out->Object = bribe;
        bribe->Discount = GetFeelingShortfall(player->GetReputation(), pick->Group, 0.6f);
        // 10.0 = DAT_06fb4438.
        double const cost = (double)(unsigned int)pick->Cost;
        bribe->Price = (int)(cost * bribe->Discount * 10.0);
        bribe->Price = (int)RoundRmMoney((unsigned int)bribe->Price); // FUN_06f35b50
        bribe->Group = pick->Group;
        bribe->TextIDs = pick->TextIDs;
        GetFactionHostileGroups(bribe->Group, bribe->IDs, 3);
        out->Kind = BAR_OFFER_BRIBE;
        break;
    }
    case BAR_OFFER_KNOW:
    {
        // The same repeat-until-offered pick over a copy of Knows, then the first element of
        // Knows bitwise equal to it.
        std::vector<BaseNpcKnow> candidates(Knows);
        std::vector<BaseNpcKnow>::const_iterator pick = PickRandom(candidates);
        while (!pick->IsOffered(player, feeling))
        {
            candidates.erase(candidates.begin() + (pick - candidates.cbegin()));
            pick = PickRandom(candidates);
        }
        std::vector<BaseNpcKnow>::const_iterator match = Knows.begin();
        for (; match != Knows.end(); ++match)
        {
            if (memcmp(&*match, &*pick, sizeof(BaseNpcKnow)) == 0)
                break;
        }
        // The scan's pointer as is (end() when nothing matched; the pick is a copy of a
        // Knows element, so a match always exists).
        out->Know = Knows.data() + (match - Knows.begin());
        out->Kind = BAR_OFFER_KNOW;
        break;
    }
    case BAR_OFFER_RUMOR:
    {
        std::vector<BarRumorChoice> rumorChoices;
        rumorChoices.reserve(Rumors.size());                         // FUN_06ef7860
        for (std::vector<BaseNpcRumor>::const_iterator it = Rumors.begin(); it != Rumors.end();
             ++it)
        {
            int weight = it->GetWeight(player, feeling);
            if (weight == 0)
                continue;

            BarRumorChoice choice;
            choice.Rumor = &*it;
            choice.Weight = (float)(double)(unsigned int)weight;
            rumorChoices.insert(rumorChoices.end(), choice);    // FUN_06f537a0
        }
        std::vector<BarRumorChoice>::const_iterator rumor = PickWeighted(rumorChoices);
        out->Rumor = (rumor != rumorChoices.end()) ? rumor->Rumor : nullptr;
        out->Kind = BAR_OFFER_RUMOR;
        break;
    }
    default:
        break;
    }
}
