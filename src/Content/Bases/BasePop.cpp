// The BasePop controller: when a player enters a base room it fills the room with the bar
// characters of the base's GF_NPCs, and it removes them again when the player leaves.
//
// The SpacePop controller is in SpaceSupport/SpacePop.cpp.
//
// Retail: Content.dll, TU18 (06eb2670-06eb3ec0).

#include "Bases/BasePop.h"

#include "Bases/BaseDB.h"                    // FContentBase, FBarCharacterList (TU17)
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"        // FContentPlayerState, FContentPlayerShip (TU46)
#include "Bases/GenericScripts.h"            // StartBarCharacterScript (TU34 FUN_06f00b60)
#include "RandomMissions/RandomMissionDB.h"           // ReleaseRmDestSystems (TU47 FUN_06f4d650)
#include "Universe/SystemInfo.h"                // PickByWeight
#include "server_pub.h"             // pub::GF
#include "server_controller.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

namespace
{
    // FUN_06eb2870: vtable 06fb454c (slot 0 FUN_06eb30d0, slot 1 FUN_06eb2940).
    class FBasePop;
    // Retail DAT_06fcef08: the BasePop instance is process-wide.
    FBasePop* GBasePopInstance = nullptr;

    class FBasePop : public IDLL
    {
    public:
        explicit FBasePop(unsigned int InControllerId);
        void HandleMessage(pub::Controller::EMessage MessageId, void const* Parms) override;

        unsigned int ControllerId;                                  // +0x04
        // +0x08 map<player id, the bar characters BasePop created for that player's room
        // visit> (node value +0x10 = vector of FBarCharacterList nodes, first +0x14 / last
        // +0x18). The dtor FUN_06eb2a30 only destroys this map.
        std::map<unsigned int, std::vector<FBarCharacterList::iterator>> PlayerNpcs;
    };

    // TU19 FUN_06eb4720 (cdecl; only caller BasePop): Out receives the index of every
    // character placement of the room whose name, split at '\' and '/' (strtok on a _strdup
    // copy, DAT_06fb4614), holds the tokens "zg", "npc", one starting with 'm' (tolower) and
    // "a" in this order (stricmp; other tokens are skipped); each placement is added once, at
    // the "a".
    void CollectBasePopPlacements(unsigned int RoomId, std::vector<int>* Out)
    {
        int const Count = pub::GF::GetNumCharacterPlacements(RoomId);
        for (int Index = 0; Index < Count; ++Index)
        {
            int State = 0;
            char* Name = _strdup(pub::GF::GetCharacterPlacementName(RoomId, Index));
            for (char* Token = std::strtok(Name, "\\/"); Token != nullptr;
                 Token = std::strtok(nullptr, "\\/"))
            {
                switch (State)
                {
                case 0:
                    if (_stricmp(Token, "zg") == 0)                     // DAT_06fb4610
                        State = 1;
                    break;
                case 1:
                    if (_stricmp(Token, "npc") == 0)                    // DAT_06fb44d0
                        State = 2;
                    break;
                case 2:
                    if (std::tolower(*Token) == 'm')
                        State = 3;
                    break;
                case 3:
                    if (_stricmp(Token, "a") == 0)
                    {
                        State = 4;
                        Out->push_back(Index);
                    }
                    break;
                default:
                    break;
                }
            }
            std::free(Name);
        }
    }

    // Inlined twice in FUN_06eb2ca0: an element uniformly -- none: the end (no rand); one: the
    // first (no rand); otherwise (rand() * n) / 32768 (signed division).
    template <typename T>
    T* PickUniform(std::vector<T>* Values)
    {
        int const Count = static_cast<int>(Values->size());
        if (Count == 0)
            return Values->data() + Values->size();
        if (Count == 1)
            return Values->data();
        return Values->data() + (rand() * Count) / 32768;
    }

    // FUN_06eb2b10 (cdecl): a bar character of Npc for Player on Placement
    // of RoomId -- the description from the GF_NPC (its nickname's string as the role, no
    // fidget), created at the front of the room (FUN_06ea9340), given the GF_NPC's offer for
    // the player (FUN_06ea8370 / FUN_06ea7ef0) and its script (FUN_06f00b60).
    FBarCharacterList::iterator CreateBasePopCharacter(FContentPlayerState* Player,
                                                       FContentBase* Base, unsigned int RoomId,
                                                       int Placement, FBaseNpc const* Npc)
    {
        FBarCharacterDesc Desc;                                             // FUN_06ea7bf0
        Desc.PlayerId = Player->PlayerId;
        Desc.Affiliation = Npc->Desc.Affiliation;
        Desc.IndividualName = Npc->Desc.IndividualName;
        Desc.Appearance.PartIds[0] = Npc->Desc.Appearance.PartIds[0];
        Desc.Appearance.PartIds[1] = Npc->Desc.Appearance.PartIds[1];
        Desc.Appearance.PartIds[2] = Npc->Desc.Appearance.PartIds[2];
        Desc.Appearance.PartIds[3] = Npc->Desc.Appearance.PartIds[3];
        Desc.Appearance.AccessoryCount = Npc->Desc.Appearance.AccessoryCount;
        for (int Index = 0; Index < static_cast<int>(Desc.Appearance.AccessoryCount); ++Index)
            Desc.Appearance.AccessoryIds[Index] = Npc->Desc.Appearance.AccessoryIds[Index];
        Desc.Voice = Npc->Desc.Voice;
        Desc.RoomId = RoomId;
        Desc.Placement = Placement;
        Desc.Nickname = Npc->Desc.Nickname;
        // The nickname's string, clamped to 31 characters (null -> empty).
        Desc.Role = Npc->Desc.Nickname.get_string();

        FBarCharacterList::iterator Character = Base->AddBarCharacter(&Desc);   // FUN_06ea9340
        FBarOffer Offer;                                                    // EH state 0
        Npc->ChooseOffer(&Offer, Player);                                   // FUN_06ea8370
        Character->SetOffer(&Offer);                                        // FUN_06ea7ef0
        StartBarCharacterScript(Character);                                 // FUN_06f00b60
        return Character;                                                   // Offer: FUN_06ea7c30
    }

    // FUN_06eb2ca0 (cdecl): fill the room up to its character_density (less
    // the player's characters already there) with GF_NPCs of the base's factions, each on a
    // placement of Placements (used placements are removed); the created characters go to Out.
    void SpawnBasePopCharacters(std::vector<int>* Placements, FContentPlayerState* Player,
                                FContentBase* Base, unsigned int RoomId,
                                std::vector<FBarCharacterList::iterator>* Out)
    {
        int Present = 0;
        FBaseRoomState* RoomState = Base->FindRoomState(&RoomId);           // FUN_06eac110
        if (RoomState != nullptr)
            Present = RoomState->CountCharacters(Player->PlayerId);         // FUN_06eac2a0
        int Wanted = Base->GetRoomDensity(RoomId) - Present;                // FUN_06eac2c0
        if (Wanted <= 0 || Placements->empty())
            return;
        Out->reserve(Wanted);

        // A copy of the factions (FUN_06eb33f0) without the ones of weight <= 0 (NaN stays) or
        // with no GF_NPC; each kept faction's GF_NPCs lose the ones whose room list is
        // non-empty and lacks RoomId.
        std::vector<FBaseFaction> Factions = Base->Factions;
        std::vector<FBaseFaction>::iterator Faction = Factions.begin();
        while (Faction != Factions.end())
        {
            if (!(Faction->Weight <= 0.0f) && !Faction->Npcs.empty())
            {
                std::vector<unsigned int>::iterator Id = Faction->Npcs.begin();
                while (Id != Faction->Npcs.end())
                {
                    // FUN_06f7b0f0 (map::find), not tested.
                    std::vector<unsigned int> const& Rooms = Base->Npcs.find(*Id)->second.Rooms;
                    if (!Rooms.empty() && std::find(Rooms.begin(), Rooms.end(), RoomId) == Rooms.end())
                        Id = Faction->Npcs.erase(Id);                       // FUN_06f69a10
                    else
                        ++Id;
                }
                if (!Faction->Npcs.empty())
                {
                    ++Faction;
                    continue;
                }
            }
            Faction = Factions.erase(Faction);            // FUN_06eb3ae0 copy + FUN_06eb3580
        }

        // A faction by weight, one of its GF_NPCs and a placement uniformly;
        // the character is created, the placement and the GF_NPC are used up (an emptied
        // faction is dropped, FUN_06eb3470).
        while (!Factions.empty() && Wanted > 0 && !Placements->empty())
        {
            FBaseFaction* Picked = PickByWeight(
                Factions.data(), Factions.data() + Factions.size(),
                [](FBaseFaction const& Entry) { return Entry.Weight; });
            std::vector<unsigned int>* Npcs = &Picked->Npcs;
            unsigned int* NpcId = PickUniform(Npcs);
            FBaseNpc const* Npc = &Base->Npcs.find(*NpcId)->second;          // FUN_06f7b0f0
            int* Placement = PickUniform(Placements);
            Out->push_back(CreateBasePopCharacter(Player, Base, RoomId, *Placement, Npc));   // FUN_06eb5770
            Placements->erase(Placements->begin() + (Placement - Placements->data()));   // FUN_06f6a640
            --Wanted;
            Npcs->erase(Npcs->begin() + (NpcId - Npcs->data()));             // FUN_06f69a10
            if (Npcs->empty())
                Factions.erase(Factions.begin() + (Picked - Factions.data()));
        }
        // Only after the draw (the early returns above skip it).
        ReleaseRmDestSystems();                                             // FUN_06f4d650
    }

    // FUN_06eb2870 (RET 4, ControllerId by value).
    FBasePop::FBasePop(unsigned int InControllerId)
        : ControllerId(InControllerId)
    {
        pub::Controller::SetHeartbeatInterval(ControllerId, -1.0f);
        if (GBasePopInstance != nullptr)
        {
            // Retail executes INT3 for a second BasePop (06eb291e, an assertion), which ends
            // the process without a debugger; with one it takes over GBasePopInstance. The port
            // takes over without the INT3.
        }
        GBasePopInstance = this;
    }

    // FUN_06eb30d0.
    void FBasePop::HandleMessage(pub::Controller::EMessage MessageId, void const* Parms)
    {
        unsigned int const* Msg = static_cast<unsigned int const*>(Parms);
        if (MessageId == pub::Controller::EMessage::LocationEnter)
        {
            // {room, player}.
            FContentPlayerState* State = FindContentPlayerState(Msg[1]);    // FUN_06f49b00
            if (State == nullptr)
                return;
            FContentBase* Base = State->GetBaseRecord();                    // FUN_06f47980
            if (Base == nullptr)
                return;
            std::vector<int> Placements;
            CollectBasePopPlacements(Msg[0], &Placements);                  // FUN_06eb4720

            // Placements the player already has a character or a lock on are dropped.
            unsigned int RoomId = Msg[0];
            FBaseRoomState* RoomState = Base->FindRoomState(&RoomId);       // FUN_06eac110
            if (RoomState != nullptr)
            {
                std::vector<int>::iterator Placement = Placements.begin();
                while (Placement != Placements.end())
                {
                    if (RoomState->HasCharacter(State->PlayerId, *Placement)     // FUN_06eac190
                        || RoomState->HasLock(State->PlayerId, *Placement))      // FUN_06eac160
                        Placement = Placements.erase(Placement);            // FUN_06f6a640
                    else
                        ++Placement;
                }
            }

            // The characters, kept per player when there are any (insert: an existing entry
            // stays as it is).
            std::vector<FBarCharacterList::iterator> Characters;
            SpawnBasePopCharacters(&Placements, State, Base, Msg[0], &Characters);   // FUN_06eb2ca0
            if (!Characters.empty())
                PlayerNpcs.insert(std::make_pair(Msg[1], Characters));      // FUN_06eb3620
        }
        else if (MessageId == pub::Controller::EMessage::LocationExit)
        {
            // {room, player}.
            std::map<unsigned int, std::vector<FBarCharacterList::iterator>>::iterator Found =
                PlayerNpcs.find(Msg[1]);                                    // FUN_06f7b0f0
            if (Found == PlayerNpcs.end())
                return;
            // Neither the state nor its base is tested.
            FContentBase* Base = FindContentPlayerState(Msg[1])->GetBaseRecord();
            for (std::vector<FBarCharacterList::iterator>::iterator It = Found->second.begin();
                 It != Found->second.end(); ++It)
            {
                (*It)->SetBehavior(0xffffffffu);                            // FUN_06ea7ce0(-1)
                FBarOffer NoOffer;                                          // EH state 0
                (*It)->SetOffer(&NoOffer);                                  // FUN_06ea7ef0
                Base->RemoveBarCharacter(-1, *It, nullptr);                 // FUN_06ea94c0
            }
            PlayerNpcs.erase(Found);                                        // FUN_06f30b60
        }
    }
}

// FUN_06eb3390: true when the BasePop instance exists and tracks
// room NPCs for this player.
bool __cdecl BasePopHasPlayer(unsigned int PlayerId)
{
    FBasePop* Instance = GBasePopInstance;
    if (Instance == nullptr)
        return false;
    return Instance->PlayerNpcs.find(PlayerId) != Instance->PlayerNpcs.end();
}

IDLL* CreateBasePop(char const* /*Name*/, unsigned int ControllerId, void const* /*Parms*/)
{
    // FUN_06eeec50: operator new(0x1c), FUN_06eb2870(ControllerId).
    return new (std::nothrow) FBasePop(ControllerId);
}
