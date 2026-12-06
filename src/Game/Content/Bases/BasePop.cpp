// The BasePop controller: when a player enters a base room it fills the room with the bar
// characters of the base's GF_NPCs, and it removes them again when the player leaves.
//
// The SpacePop controller is in SpaceSupport/SpacePop.cpp.
//
// Retail: Content.dll, TU18 (06eb2670-06eb3ec0).

#include "BasePop.h"

#include "BaseDB.h"                    // CContentBase, BarCharacterList (TU17)
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"        // CContentPlayerState, CContentPlayerShip (TU46)
#include "Core/RandomIndex.h"
#include "GenericScripts.h"            // StartBarCharacterScript (TU34 FUN_06f00b60)
#include "RandomMissions/RandomMissionDB.h"           // ReleaseRmDestSystems (TU47 FUN_06f4d650)
#include "Universe/SystemInfo.h"                // PickByWeight
#include "Server/Pub.h"             // pub::GF
#include "Server/Controller.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

// Types and helpers local to this file.
namespace
{
    // FUN_06eb2870: vtable 06fb454c (slot 0 FUN_06eb30d0, slot 1 FUN_06eb2940).
    class CBasePop;
    // Retail DAT_06fcef08: the BasePop instance is process-wide.
    CBasePop* g_BasePopInstance = nullptr;

    class CBasePop : public IDLL
    {
    public:
        explicit CBasePop(unsigned int inControllerID);
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        bool HasPlayer(unsigned int playerID) const { return m_PlayerNpcs.find(playerID) != m_PlayerNpcs.end(); }

    private:
        unsigned int m_ControllerID;                                 // +0x04
        // +0x08 map<player id, the bar characters BasePop created for that player's room
        // visit> (node value +0x10 = vector of BarCharacterList nodes, first +0x14 / last
        // +0x18). The dtor FUN_06eb2a30 only destroys this map.
        std::map<unsigned int, std::vector<BarCharacterList::iterator>> m_PlayerNpcs;
    };

    // TU19 FUN_06eb4720 (cdecl; only caller BasePop): Out receives the index of every
    // character placement of the room whose name, split at '\' and '/' (strtok on a _strdup
    // copy, DAT_06fb4614), holds the tokens "zg", "npc", one starting with 'm' (tolower) and
    // "a" in this order (stricmp; other tokens are skipped); each placement is added once, at
    // the "a".
    void CollectBasePopPlacements(unsigned int roomID, std::vector<int>* out)
    {
        int const count = pub::GF::GetNumCharacterPlacements(roomID);
        for (int index = 0; index < count; ++index)
        {
            int state = 0;
            char* name = _strdup(pub::GF::GetCharacterPlacementName(roomID, index));
            for (char* token = std::strtok(name, "\\/"); token != nullptr;
                 token = std::strtok(nullptr, "\\/"))
            {
                switch (state)
                {
                case 0:
                    if (_stricmp(token, "zg") == 0)                     // DAT_06fb4610
                        state = 1;
                    break;
                case 1:
                    if (_stricmp(token, "npc") == 0)                    // DAT_06fb44d0
                        state = 2;
                    break;
                case 2:
                    if (std::tolower(*token) == 'm')
                        state = 3;
                    break;
                case 3:
                    if (_stricmp(token, "a") == 0)
                    {
                        state = 4;
                        out->push_back(index);
                    }
                    break;
                default:
                    break;
                }
            }
            std::free(name);
        }
    }

    // Inlined twice in FUN_06eb2ca0: an element uniformly -- none: the end (no rand); one: the
    // first (no rand); otherwise (rand() * n) / 32768 (signed division).
    template <typename T>
    T* PickUniform(std::vector<T>* values)
    {
        int const count = static_cast<int>(values->size());
        if (count == 0)
            return values->data() + values->size();
        if (count == 1)
            return values->data();
        return values->data() + RandomIndex(count);
    }

    // FUN_06eb2b10 (cdecl): a bar character of Npc for Player on Placement
    // of RoomId -- the description from the GF_NPC (its nickname's string as the role, no
    // fidget), created at the front of the room (FUN_06ea9340), given the GF_NPC's offer for
    // the player (FUN_06ea8370 / FUN_06ea7ef0) and its script (FUN_06f00b60).
    BarCharacterList::iterator CreateBasePopCharacter(CContentPlayerState* player,
                                                       CContentBase* base, unsigned int roomID,
                                                       int placement, BaseNpc const* npc)
    {
        BarCharacterDesc desc;                                             // FUN_06ea7bf0
        desc.playerID = player->GetPlayerID();
        desc.affiliation = npc->m_Desc.m_Affiliation;
        desc.individualName = npc->m_Desc.m_IndividualName;
        desc.appearance.m_PartIDs[0] = npc->m_Desc.m_Appearance.m_PartIDs[0];
        desc.appearance.m_PartIDs[1] = npc->m_Desc.m_Appearance.m_PartIDs[1];
        desc.appearance.m_PartIDs[2] = npc->m_Desc.m_Appearance.m_PartIDs[2];
        desc.appearance.m_PartIDs[3] = npc->m_Desc.m_Appearance.m_PartIDs[3];
        desc.appearance.m_AccessoryCount = npc->m_Desc.m_Appearance.m_AccessoryCount;
        for (int index = 0; index < (int)desc.appearance.m_AccessoryCount; ++index)
            desc.appearance.m_AccessoryIDs[index] = npc->m_Desc.m_Appearance.m_AccessoryIDs[index];
        desc.voice = npc->m_Desc.m_Voice;
        desc.roomID = roomID;
        desc.placement = placement;
        desc.nickname = npc->m_Desc.m_Nickname;
        // The nickname's string, clamped to 31 characters (null -> empty).
        desc.role = npc->m_Desc.m_Nickname.GetString();

        BarCharacterList::iterator character = base->AddBarCharacter(&desc);   // FUN_06ea9340
        BarOffer offer;                                                    // EH state 0
        npc->ChooseOffer(&offer, player);                                   // FUN_06ea8370
        character->SetOffer(&offer);                                        // FUN_06ea7ef0
        StartBarCharacterScript(character);                                 // FUN_06f00b60
        return character;                                                   // Offer: FUN_06ea7c30
    }

    // FUN_06eb2ca0 (cdecl): fill the room up to its character_density (less
    // the player's characters already there) with GF_NPCs of the base's factions, each on a
    // placement of Placements (used placements are removed); the created characters go to Out.
    void SpawnBasePopCharacters(std::vector<int>* placements, CContentPlayerState* player,
                                CContentBase* base, unsigned int roomID,
                                std::vector<BarCharacterList::iterator>* out)
    {
        int present = 0;
        BaseRoomState* roomState = base->FindRoomState(&roomID);           // FUN_06eac110
        if (roomState != nullptr)
            present = roomState->CountCharacters(player->GetPlayerID());         // FUN_06eac2a0
        int wanted = base->GetRoomDensity(roomID) - present;                // FUN_06eac2c0
        if (wanted <= 0 || placements->empty())
            return;
        out->reserve(wanted);

        // A copy of the factions (FUN_06eb33f0) without the ones of weight <= 0 (NaN stays) or
        // with no GF_NPC; each kept faction's GF_NPCs lose the ones whose room list is
        // non-empty and lacks RoomId.
        std::vector<BaseFaction> factions = base->GetFactions();
        std::vector<BaseFaction>::iterator faction = factions.begin();
        while (faction != factions.end())
        {
            if (!(faction->weight <= 0.0f) && !faction->npcs.empty())
            {
                std::vector<unsigned int>::iterator id = faction->npcs.begin();
                while (id != faction->npcs.end())
                {
                    // FUN_06f7b0f0 (map::find), not tested.
                    std::vector<unsigned int> const& rooms = base->GetNpcs().find(*id)->second.m_Rooms;
                    if (!rooms.empty() && std::find(rooms.begin(), rooms.end(), roomID) == rooms.end())
                        id = faction->npcs.erase(id);                       // FUN_06f69a10
                    else
                        ++id;
                }
                if (!faction->npcs.empty())
                {
                    ++faction;
                    continue;
                }
            }
            faction = factions.erase(faction);            // FUN_06eb3ae0 copy + FUN_06eb3580
        }

        // A faction by weight, one of its GF_NPCs and a placement uniformly;
        // the character is created, the placement and the GF_NPC are used up (an emptied
        // faction is dropped, FUN_06eb3470).
        while (!factions.empty() && wanted > 0 && !placements->empty())
        {
            BaseFaction* picked = PickByWeight(
                factions.data(), factions.data() + factions.size(),
                [](BaseFaction const& entry) { return entry.weight; });
            std::vector<unsigned int>* npcs = &picked->npcs;
            unsigned int* npcID = PickUniform(npcs);
            BaseNpc const* npc = &base->GetNpcs().find(*npcID)->second;          // FUN_06f7b0f0
            int* placement = PickUniform(placements);
            out->push_back(CreateBasePopCharacter(player, base, roomID, *placement, npc));   // FUN_06eb5770
            placements->erase(placements->begin() + (placement - placements->data()));   // FUN_06f6a640
            --wanted;
            npcs->erase(npcs->begin() + (npcID - npcs->data()));             // FUN_06f69a10
            if (npcs->empty())
                factions.erase(factions.begin() + (picked - factions.data()));
        }
        // Only after the draw (the early returns above skip it).
        ReleaseRmDestSystems();                                             // FUN_06f4d650
    }

    // FUN_06eb2870 (RET 4, ControllerId by value).
    CBasePop::CBasePop(unsigned int inControllerID)
        : m_ControllerID(inControllerID)
    {
        pub::Controller::SetHeartbeatInterval(m_ControllerID, -1.0f);
        if (g_BasePopInstance != nullptr)
        {
            // Retail executes INT3 for a second BasePop (06eb291e, an assertion), which ends
            // the process without a debugger; with one it takes over g_BasePopInstance. The port
            // takes over without the INT3.
        }
        g_BasePopInstance = this;
    }

    // FUN_06eb30d0.
    void CBasePop::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        pub::Controller::LocationMessage const* msg =
            static_cast<pub::Controller::LocationMessage const*>(parms);
        if (messageID == pub::Controller::Message::LOCATION_ENTER)
        {
            CContentPlayerState* state = FindContentPlayerState(msg->playerID);    // FUN_06f49b00
            if (state == nullptr)
                return;
            CContentBase* base = state->GetBaseRecord();                    // FUN_06f47980
            if (base == nullptr)
                return;
            std::vector<int> placements;
            CollectBasePopPlacements(msg->locationID, &placements);                  // FUN_06eb4720

            // Placements the player already has a character or a lock on are dropped.
            unsigned int roomID = msg->locationID;
            BaseRoomState* roomState = base->FindRoomState(&roomID);       // FUN_06eac110
            if (roomState != nullptr)
            {
                std::vector<int>::iterator placement = placements.begin();
                while (placement != placements.end())
                {
                    if (roomState->HasCharacter(state->GetPlayerID(), *placement)     // FUN_06eac190
                        || roomState->HasLock(state->GetPlayerID(), *placement))      // FUN_06eac160
                        placement = placements.erase(placement);            // FUN_06f6a640
                    else
                        ++placement;
                }
            }

            // The characters, kept per player when there are any (insert: an existing entry
            // stays as it is).
            std::vector<BarCharacterList::iterator> characters;
            SpawnBasePopCharacters(&placements, state, base, msg->locationID, &characters);   // FUN_06eb2ca0
            if (!characters.empty())
                m_PlayerNpcs.insert(std::make_pair(msg->playerID, characters));      // FUN_06eb3620
        }
        else if (messageID == pub::Controller::Message::LOCATION_EXIT)
        {
            std::map<unsigned int, std::vector<BarCharacterList::iterator>>::iterator found =
                m_PlayerNpcs.find(msg->playerID);                                    // FUN_06f7b0f0
            if (found == m_PlayerNpcs.end())
                return;
            // Neither the state nor its base is tested.
            CContentBase* base = FindContentPlayerState(msg->playerID)->GetBaseRecord();
            for (std::vector<BarCharacterList::iterator>::iterator it = found->second.begin();
                 it != found->second.end(); ++it)
            {
                (*it)->SetBehavior(0xffffffff);                            // FUN_06ea7ce0(-1)
                BarOffer noOffer;                                          // EH state 0
                (*it)->SetOffer(&noOffer);                                  // FUN_06ea7ef0
                base->RemoveBarCharacter(-1, *it, nullptr);                 // FUN_06ea94c0
            }
            m_PlayerNpcs.erase(found);                                        // FUN_06f30b60
        }
    }
} // namespace

// FUN_06eb3390: true when the BasePop instance exists and tracks
// room NPCs for this player.
bool __cdecl BasePopHasPlayer(unsigned int playerID)
{
    CBasePop* instance = g_BasePopInstance;
    if (instance == nullptr)
        return false;
    return instance->HasPlayer(playerID);
}

IDLL* CreateBasePop(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    // FUN_06eeec50: operator new(0x1c), FUN_06eb2870(ControllerId).
    return new (std::nothrow) CBasePop(controllerID);
}
