// The random mission object: FRandomMissionObject, the TU38 mission object that every random
// mission controller derives from (players, objectives, reputation, group changes and the state
// machine events).
//
// Declared in RandomMissionObject.h.
//
// Retail: Content.dll, TU47 (06f4a780-06f4ed80).

#include "RandomMissions/RandomMissionObject.h"

#include "RandomMissions/RandomMissionDB.h"

#include "RandomMissions/RandomMission.h"
#include "Core/ContentInternal.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "Core/ContentSort.h"        // ContentSort (VC6 std::sort, FUN_06f4a9f0's tail)
#include "Core/ContentStageNames.h"
#include "NPCs/Cargo.h"              // PickFactionShipLineArch (TU44)
#include "SpaceSupport/DockQueues.h"         // PlaceFormationBlocks (TU53)
#include "Encounters/EncounterParams.h"    // FEncounterShip
#include "Encounters/Formations.h"         // SetMatrixIdentity
#include "NPCs/FactionProps.h"
#include "Missions/MissionObjList.h"     // CreateObjListDirective, FObjListGotoShip (TU40)
#include "NPCs/NpcNames.h"           // FNpcNameRequest / BuildNpcName (TU42)
#include "NPCs/NpcShip.h"            // FContentNpcShipParams (TU43)
#include "NPCs/NpcArchetypes.h"           // FNpcShipArch
#include "Missions/ObjListDirective.h"
#include "Encounters/RandomEncounters.h"   // TU31 classes
#include "Core/ContentRef.h"          // TRefHandle (FUN_06f28e10 holders)
#include "SpaceSupport/SpacePaths.h"         // BuildNnPath (FUN_06f5ea40)
#include "Universe/SystemConnections.h"
#include "Universe/SystemInfo.h"
#include "common_id.h"
#include "common_ini.h"
#include "server_pub.h"
#include "server_controller.h"
#include "common_csys.h"        // Transform, Matrix (pub::SpaceObj::GetEmptyPos / GetLocation)
#include "server_cobject.h"     // pub::SpaceObj::IsPosEmpty / GetEmptyPos
#include "string_ids.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <string.h>

// ---------------------------------------------------------------------------------------
// TU47 -- the random mission object base (FRandomMissionObject, RandomMissionObject.h).
// ---------------------------------------------------------------------------------------

namespace
{
    // DAT_06fd0c8c: live random mission objects. Retail never reads it.
    int GRmMissionObjectCount = 0;

    // .rdata DAT_06fb5810 (1.0f): a position counts as set when one axis squared exceeds it.
    float const GRmPositionAxisSq = 1.0f;
    // .rdata DAT_06fb8570 (1.0e6f): squared reach of the first path objective (1000 units).
    double const GRmPathReachSq = 1000000.0;
    // .rdata DAT_06fbb23c (0.25f): +0x14 of the victory / failure music.
    float const GRmMusicFade = 0.25f;

    // The axis tests of FUN_06f4b870 and FUN_06f4b9e0: any axis whose square is not
    // <= 1.0f (unordered included) makes the position usable.
    bool RmHasPosition(Vector const& Position)
    {
        return !(Position.x * Position.x <= GRmPositionAxisSq) ||
               !(Position.y * Position.y <= GRmPositionAxisSq) ||
               !(Position.z * Position.z <= GRmPositionAxisSq);
    }

    // FUN_06f4d200: (rand() * Range) / 32768 as a signed shift.
    int RmRandomBelow(int Range)
    {
        int const Product = rand() * Range;
        return (Product + ((Product >> 31) & 0x7fff)) >> 15;
    }

    // The music local of FUN_06f4c6f0 / FUN_06f4c9c0.
    pub::Audio::Tryptich RmMissionMusic(char const* Nickname)
    {
        pub::Audio::Tryptich Music;
        Music.SpaceMusic = 0;
        Music.DangerMusic = 0;
        Music.BattleMusic = 0;
        Music.OverrideMusic = pub::GetNicknameId(Nickname);
        Music.bPlayOnce = 1;
        std::memcpy(&Music.FadeBits, &GRmMusicFade, sizeof(float));
        return Music;
    }
}

// FUN_06f4b0d0. The TU38 base is FUN_06f0e3e0, the group ctor takes DAT_06fcf254. SetPlayer
// (slot 18) and the TU38 GetOrCreatePlayer (slot 2, FUN_06f1b6d0) are called directly, not
// virtually.
FRandomMissionObject::FRandomMissionObject(unsigned int const* InControllerId,
                                           FRandomMissionData* InData)
    : FMissionObject(InControllerId, InData)
    , StateMachineGroup(GMessageRouter)
    , Data(InData)
{
    MissionOffer = Data->Description;
    HeartbeatInterval = 1.0f;
    pub::Controller::SetHeartbeatInterval(ControllerId, 1.0f);
    FRandomMissionObject::SetPlayer(Data->PlayerId);
    ++GRmMissionObjectCount;
    for (int Index = 0; Index < static_cast<int>(PlayerStates.size()); ++Index)
    {
        FMissionPlayer* Record = FMissionObject::GetOrCreatePlayer(PlayerStates[Index]->PlayerId);
        if (Record->GetForceResendObjectives())
            Record->SetForceResendObjectives(false);
        Record->SendPlaceholderObjective();
    }
    {
        // The empty FmtStr is destroyed before the second message.
        FmtStr Empty;
        pub::Player::DisplayMissionMessage(Data->PlayerId, Empty,
                                           MISSION_MSG_PRUNE_HISTORY, true);
    }
    pub::Player::DisplayMissionMessage(Data->PlayerId, MissionOffer, MISSION_MSG_HISTORY,
                                       true);
}

// FUN_06f4b460. Retail order: +0x224, +0x20c, +0x1fc, the parms holder +0x1f8 (FUN_06fa0330
// inlined), +0x1e4, the group, the TU38 base (FUN_06f0ed00) -- the port's reverse
// declaration order.
FRandomMissionObject::~FRandomMissionObject()
{
    --GRmMissionObjectCount;
}

// LAB_06f4b650. No null test on the record.
FMissionPlayer* FRandomMissionObject::GetOrCreatePlayer(unsigned int InPlayerId)
{
    FMissionPlayer* Record = FMissionObject::GetOrCreatePlayer(InPlayerId);
    if (Record->GetForceResendObjectives())
        Record->SetForceResendObjectives(false);
    return Record;
}

// FUN_06f4c3b0. The TU38 base body is FUN_06f1ca50. No null tests on the group
// (FUN_06f481c0) or on the member states.
void FRandomMissionObject::SetPlayer(unsigned int InPlayerId)
{
    PlayerStateMap.clear();
    PlayerStates.clear();
    FMissionObject::SetPlayer(InPlayerId);
    if (InPlayerId == 0)
    {
        PlayerId = 0;
        PlayerState = nullptr;
        return;
    }
    std::vector<unsigned int> Members;
    PlayerState->GetGroupMembers(&Members);
    for (int Index = 0; Index < static_cast<int>(Members.size()); ++Index)
    {
        FContentPlayerState* State = FindContentPlayerState(Members[Index]);
        PlayerStateMap.insert(
            std::map<unsigned int, FContentPlayerState*>::value_type(Members[Index], State));
        PlayerStates.push_back(State);
        std::wstring Name;
        State->GetName(&Name);
        AddPlayerName(Name);
    }
}

// Inlined twice in retail (in SetPlayer and in FUN_06f4cb76's range). The count grows only
// while fewer than 8 names are listed; the second lookup (FUN_06f4daa0) is retail's.
void FRandomMissionObject::AddPlayerName(std::wstring const& Name)
{
    if (std::find(PlayerNames.begin(), PlayerNames.end(), Name) != PlayerNames.end())
        return;
    if (PlayerNames.size() < 8)
        ++PlayerCount;
    if (std::find(PlayerNames.begin(), PlayerNames.end(), Name) == PlayerNames.end())
        PlayerNames.insert(PlayerNames.end(), Name);
}

// LAB_06f4b680. The TU38 body is reached from OnStateEvent.
void FRandomMissionObject::HandleMissionMessage(pub::Controller::EMessage MessageId,
                                                void const* MessageParms)
{
    // SMControllerEvent (common_net.h, Common.dll's export) keeps the message id as a plain int
    // in its +0x08 field (named ControllerId there); the readers in OnStateEvent cast it back.
    SMControllerEvent Event(static_cast<int>(MessageId), MessageParms);
    process(&Event);
}

// FUN_06f4c9c0; the TU38 body is FUN_06f0fda0. No flag reset here (unlike FailMission).
void FRandomMissionObject::OnMissionSucceed()
{
    pub::Audio::Tryptich const Music = RmMissionMusic("music_victory");
    for (int Index = 0; Index < static_cast<int>(PlayerStates.size()); ++Index)
    {
        FContentPlayerState* State = PlayerStates[Index];
        State->CountRandomMissionCompleted(MissionType);
        if (State->ShipObject != nullptr)
            pub::Audio::SetMusic(State->PlayerId, Music);
    }
    unsigned int const Group = static_cast<unsigned int>(Data->OfferGroup);
    float const Rate = GetFactionEventRate(Group, 1);
    ChangeGroupReputationAlways(Group, Rate);
    FMissionObject::OnMissionSucceed();
}

// LAB_06f4b6c0.
std::vector<FContentPlayerState*>* FRandomMissionObject::GetPlayerStates()
{
    return &PlayerStates;
}

// LAB_06f4b6d0.
std::map<unsigned int, FContentPlayerState*>* FRandomMissionObject::GetPlayerStateMap()
{
    return &PlayerStateMap;
}

// LAB_06f4b7b0. A single listed name leaves *bChanged as it is. Objectives.Add is
// FUN_06f1cc40 (no null test).
bool FRandomMissionObject::UpdatePlayerCountObjective(FMissionPlayer* Player, bool* bChanged)
{
    if (PlayerNames.size() == 1)
        return *bChanged;
    std::list<FMissionObjective*>& List = Player->Objectives.Objectives;
    std::list<FMissionObjective*>::iterator It = List.begin();
    for (; It != List.end(); ++It)
    {
        if ((*It)->GetType() == NNOBJ_TYPE8)
            break;
    }
    if (It != List.end())
    {
        FNNObjectiveType8* Existing = static_cast<FNNObjectiveType8*>(*It);
        if (PlayerCount > 0 && Existing->Value != static_cast<unsigned int>(PlayerCount - 1))
        {
            Existing->Value = static_cast<unsigned int>(PlayerCount - 1);
            Existing->Objective.Type |= 0x50;
            Existing->BuildDescription();
            *bChanged = true;
        }
        return *bChanged;
    }
    FNNObjectiveType8* Created = static_cast<FNNObjectiveType8*>(Player->Objectives.Add(8, this));
    Created->Objective.Type = 0x58;
    Created->bHidden = 0;
    Created->Ids = 0x331a;
    Created->Value = static_cast<unsigned int>(PlayerCount - 1);
    Created->BuildDescription();
    *bChanged = true;
    return *bChanged;
}

// LAB_06f4bd00.
int FRandomMissionObject::DecrementPlayerCount()
{
    --PlayerCount;
    return PlayerCount;
}

// LAB_06f4bd10.
int FRandomMissionObject::IncrementPlayerCount()
{
    ++PlayerCount;
    return PlayerCount;
}

// LAB_06f4bd20.
int FRandomMissionObject::GetPlayerCount()
{
    return PlayerCount;
}

// FUN_06f4c6f0. Reason 1 is an abort. ClearObjectives is FUN_06f1b3d0.
void FRandomMissionObject::FailMission(int Reason)
{
    pub::Audio::Tryptich const Music = RmMissionMusic("music_failure");
    for (int Index = 0; Index < static_cast<int>(PlayerStates.size()); ++Index)
    {
        FContentPlayerState* State = PlayerStates[Index];
        State->SetFlags(0);
        if (Reason == 1)
            State->CountRandomMissionAborted(MissionType);
        else
            State->CountRandomMissionFailed(MissionType);
        if (State->ShipObject != nullptr)
            pub::Audio::SetMusic(State->PlayerId, Music);
    }
    unsigned int const Group = static_cast<unsigned int>(Data->OfferGroup);
    float const Rate = GetFactionEventRate(Group, Reason == 1 ? 3 : 2);
    ChangeGroupReputation(Group, Rate, Reason != 1);
    ClearObjectives();
    EndMission();
    FContentPlayerState* Owner = FindContentPlayerState(PlayerId);
    if (Owner != nullptr && Owner->GetLiveMission() == ControllerId)
        Owner->EndLiveMission(ControllerId, VNPC_MISSION_FAILED, true);
}

// FUN_06f4c830. Retail erases the map's find result without an end test (FUN_06f20e00); the
// port erases by key. Retail does not test the state before the count / EndLiveMission calls;
// the port returns for a missing state.
void FRandomMissionObject::RemoveMissionPlayer(unsigned int InPlayerId, int Reason)
{
    unsigned int const Group = static_cast<unsigned int>(Data->OfferGroup);
    float const Rate = GetFactionEventRate(Group, Reason == 1 ? 3 : 2);
    ChangePlayerReputation(InPlayerId, Group, Rate, false, true);
    RemovePlayerById(InPlayerId);
    PlayerStateMap.erase(InPlayerId);
    PlayerStates.clear();
    for (std::map<unsigned int, FContentPlayerState*>::iterator It = PlayerStateMap.begin();
         It != PlayerStateMap.end(); ++It)
        PlayerStates.push_back(It->second);
    if (!PlayerStateMap.empty())
        FMissionObject::SetPlayer(PlayerStateMap.begin()->first);
    else
        FMissionObject::SetPlayer(0);
    // Retail tests the state only around SetFlags and uses it untested below (06f4c830); the
    // port returns when the player has no state.
    FContentPlayerState* State = FindContentPlayerState(InPlayerId);
    if (State == nullptr)
        return;
    State->SetFlags(0);
    if (Reason == 1)
    {
        State->CountRandomMissionAborted(MissionType);
        State->EndLiveMission(ControllerId, VNPC_MISSION_ABORTED, false);
        return;
    }
    if (Reason == 0xe)
        return;
    State->CountRandomMissionFailed(MissionType);
    State->EndLiveMission(ControllerId, VNPC_MISSION_FAILED, false);
}

// FUN_06f4b6e0.
void FRandomMissionObject::RefreshAllObjectives()
{
    for (int Index = 0; Index < static_cast<int>(PlayerStates.size()); ++Index)
        RefreshObjectives(PlayerStates[Index]->PlayerId);
}

// LAB_06f4b720. SendObjectives is FUN_06f1d110.
void FRandomMissionObject::RefreshObjectives(unsigned int InPlayerId)
{
    FMissionPlayer* Record = GetOrCreatePlayer(InPlayerId);
    if (Record == nullptr)
        return;
    bool bPathChanged = false;
    bool bDockedChanged = false;
    bool bCountChanged = false;
    UpdatePathObjectives(Record, &bPathChanged);
    UpdateDockedObjective(Record, &bDockedChanged);
    if (!pub::SinglePlayer())
        UpdatePlayerCountObjective(Record, &bCountChanged);
    if (bDockedChanged || bPathChanged || bCountChanged)
        Record->SendObjectives();
}

// LAB_06f4b870: the "docked" objective (ids 0x3319) is shown while the player has no ship.
// CreateMissionObjective is FUN_06f19cd0 (no null test).
bool FRandomMissionObject::UpdateDockedObjective(FMissionPlayer* Player, bool* bChanged)
{
    *bChanged = false;
    FMissionObjective* Front = Player->Objectives.GetFront();
    if (Player->PlayerState->ShipObject == nullptr)
    {
        if (Front != nullptr && Front->Ids == 0x3319)
            return *bChanged;
        FContentPlayerState* State = FindContentPlayerState(Player->PlayerId);
        if (State == nullptr)
            return false;
        Vector Position;
        State->GetPosition(&Position);
        if (!RmHasPosition(Position))
            return false;
        FMissionObjective* Created = nullptr;
        CreateMissionObjective(NNOBJ_NAVMARKER, this, &Created);
        Created->bHidden = 0;
        Created->Ids = 0x3319;
        Created->Objective.Type = 0x10;
        FNNObjectiveNavMarker* Marker = static_cast<FNNObjectiveNavMarker*>(Created);
        Marker->Marker.Data[0] = State->GetSystemId();
        Marker->Marker.Data[1] = 0;
        std::memcpy(&Marker->Marker.Data[2], &Position, sizeof(Vector));
        Player->Objectives.Objectives.push_front(Created);
        *bChanged = true;
        return *bChanged;
    }
    if (Front != nullptr && Front->Ids == 0x3319)
    {
        Player->Objectives.PopFront();
        *bChanged = true;
    }
    return *bChanged;
}

// FUN_06f4b9e0. In a trade lane (FUN_06f57710), once per trip, a first type 5 objective
// within 1000 units is popped; otherwise the path is rebuilt towards the next jump of the
// route (FUN_06f29c10, FUN_06f2a190). The early returns that leave *bChanged unset are
// retail's.
bool FRandomMissionObject::UpdatePathObjectives(FMissionPlayer* Player, bool* bChanged)
{
    unsigned int const TargetSystem = static_cast<unsigned int>(GetTargetSystemId());
    if (TargetSystem == 0)
    {
        *bChanged = false;
        return false;
    }
    FContentPlayerState* State = FindContentPlayerState(Player->PlayerId);
    if (State == nullptr)
        return false;
    Vector Position;
    State->GetPosition(&Position);
    if (!RmHasPosition(Position))
        return false;
    FMissionObjectiveList* List = &Player->Objectives;
    FSystemInfo* System = State->GetSystemRecord();
    if (System == nullptr || System->SystemId == TargetSystem)
    {
        *bChanged = false;
        return false;
    }
    FContentPlayerShip* Ship = State->ShipObject;
    if (Ship != nullptr && Ship->IsInTradeLane())
    {
        if (Player->bTradelanePathChecked != 0)
            return *bChanged;
        Player->bTradelanePathChecked = 1;
        if (List->Objectives.empty())
            return *bChanged;
        FMissionObjective* Front = List->GetFront();
        if (Front->GetType() != NNOBJ_TYPE5)
            return *bChanged;
        Vector Now;
        State->GetPosition(&Now);
        FNNObjectiveType5 const* Leg = static_cast<FNNObjectiveType5 const*>(Front);
        Vector LegPoint;
        std::memcpy(&LegPoint, &Leg->Marker.Data[2], sizeof(Vector));
        // FUN_06eb7810: each difference is stored as a float; the sum y*y + z*z + x*x stays
        // on the x87 stack. Unordered keeps the objective.
        float const DeltaX = Now.x - LegPoint.x;
        float const DeltaY = Now.y - LegPoint.y;
        float const DeltaZ = Now.z - LegPoint.z;
        double const DistanceSq = static_cast<double>(DeltaY) * DeltaY +
                                  static_cast<double>(DeltaZ) * DeltaZ +
                                  static_cast<double>(DeltaX) * DeltaX;
        if (!(DistanceSq <= GRmPathReachSq))
            return *bChanged;
        List->PopFront();
        *bChanged = true;
        return true;
    }
    Player->bTradelanePathChecked = 0;
    unsigned int const JumpObject =
        GetNextHopConnectionObject(System->SystemId, TargetSystem, GetJumpPreference());
    // Retail's stack slot keeps whatever it held when FUN_06f2a190 finds no connection.
    Vector JumpPosition = {0.0f, 0.0f, 0.0f};
    GetConnectionPosition(System->SystemId, JumpObject, &JumpPosition);
    std::list<FNnPathLeg> Legs;
    // BuildNnPath is FUN_06f5ea40; its result is not read.
    float const NoRange = 0.0f;
    BuildNnPath(System, &Position, &JumpPosition, &Legs, 0x19, &NoRange, 1);
    *bChanged = BuildPathObjectives(System, &Legs, List, 0x330e + RmRandomBelow(5), IDS_BLANK, IDS_OBJECTIVE_DOCK_JUMPGATE,
                                    JumpObject, 0x5a, 9, 0x1a, nullptr);
    return *bChanged;
}

// LAB_06f4cd50. ApplyFactionReputationChange is FUN_06f50c50.
void FRandomMissionObject::ChangePlayerReputation(unsigned int InPlayerId, unsigned int Group,
                                                  float Delta, bool bForce, bool bEmpathy)
{
    if (!bForce && HasReputationEntry(InPlayerId, Group))
        return;
    std::wstring Name;
    pub::Player::GetName(InPlayerId, Name);
    // The pair lives to the end of the function; the insert takes a converted
    // pair<const wstring, uint> copy that dies right after the insert (FUN_06f4d7c0).
    std::pair<std::wstring, unsigned int> const Entry(Name, Group);
    ReputationChanges.insert(std::multimap<std::wstring, unsigned int>::value_type(Entry));
    // Retail reads the result into the bForce argument slot.
    int Reputation = 0;
    pub::Player::GetRep(InPlayerId, Reputation);
    ApplyFactionReputationChange(Reputation, Delta, Group, bEmpathy);
}

// LAB_06f4cf50.
void FRandomMissionObject::ChangePlayerReputationAlways(unsigned int InPlayerId, unsigned int Group,
                                                        float Delta)
{
    int Reputation = 0;
    pub::Player::GetRep(InPlayerId, Reputation);
    ApplyFactionReputationChange(Reputation, Delta, Group, true);
}

// FUN_06f4cf80.
void FRandomMissionObject::ChangeGroupReputation(unsigned int Group, float Delta, bool bEmpathy)
{
    for (std::map<unsigned int, FContentPlayerState*>::iterator It = PlayerStateMap.begin();
         It != PlayerStateMap.end(); ++It)
        ChangePlayerReputation(It->first, Group, Delta, false, bEmpathy);
}

// FUN_06f4d010.
void FRandomMissionObject::ChangeGroupReputationAlways(unsigned int Group, float Delta)
{
    for (std::map<unsigned int, FContentPlayerState*>::iterator It = PlayerStateMap.begin();
         It != PlayerStateMap.end(); ++It)
        ChangePlayerReputationAlways(It->first, Group, Delta);
}

// FUN_06f4d090. Retail quirk: the walk from the name's first entry runs to the END of the
// multimap, not of the name's range: any entry from there on with value Group answers true.
bool FRandomMissionObject::HasReputationEntry(unsigned int InPlayerId, unsigned int Group)
{
    std::wstring Name;
    pub::Player::GetName(InPlayerId, Name);
    std::multimap<std::wstring, unsigned int>::iterator It = ReputationChanges.lower_bound(Name);
    if (It != ReputationChanges.end() && Name < It->first)
        It = ReputationChanges.end();
    for (; It != ReputationChanges.end(); ++It)
    {
        if (It->second == Group)
            return true;
    }
    return false;
}

// FUN_06f4be60. pub::GetSystem writes into the argument slot, so a failed lookup compares
// equal to SystemId.
void FRandomMissionObject::UpdatePlayerSystemFlags(unsigned int InPlayerId, unsigned int SystemId)
{
    std::map<unsigned int, FContentPlayerState*>::iterator Entry = PlayerStateMap.find(InPlayerId);
    if (Entry == PlayerStateMap.end())
        return;
    FContentPlayerState* State = Entry->second;
    if (SystemId == Data->DestSys)
    {
        if (State->ShipObject != nullptr)
            State->SetFlags(State->GetFlags() | PLAYER_FLAG_MISSION_AREA | PLAYER_FLAG_MISSION_DEST_SYSTEM);
        return;
    }
    unsigned int OfferSystem = SystemId;
    pub::GetSystem(OfferSystem, Data->OfferBase);
    if (SystemId == OfferSystem)
    {
        if (State->ShipObject != nullptr)
            State->SetFlags(State->GetFlags() | PLAYER_FLAG_MISSION_AREA);
        return;
    }
    if (State->ShipObject != nullptr)
        State->SetFlags(State->GetFlags() &
                        ~(PLAYER_FLAG_MISSION_AREA | PLAYER_FLAG_MISSION_DEST_SYSTEM));
}

// FUN_06f4bd30. No null test on the player state (FUN_06f49b00); JoinMission is FUN_06f48ba0.
void FRandomMissionObject::RejoinPlayer(unsigned int InPlayerId)
{
    FContentPlayerState* State = FindContentPlayerState(InPlayerId);
    if (PlayerId == InPlayerId)
        PlayerState = State;
    State->JoinMission(&ControllerId, State->PlayerId, false, 0);
    PlayerStateMap.insert(std::map<unsigned int, FContentPlayerState*>::value_type(InPlayerId, nullptr))
        .first->second = State;
    PlayerStates.clear();
    for (std::map<unsigned int, FContentPlayerState*>::iterator It = PlayerStateMap.begin();
         It != PlayerStateMap.end(); ++It)
        PlayerStates.push_back(FindContentPlayerState(It->first));
    FMissionPlayer* Record = FindPlayer(InPlayerId);
    if (Record != nullptr)
    {
        Record->PlayerState = State;
        RemovePlayer(Record);
    }
}

// FUN_06f4c610: alone in his group, the player aborts the mission.
void FRandomMissionObject::OnPlayerLeftGroup(unsigned int const* InPlayerId)
{
    std::map<unsigned int, FContentPlayerState*>::iterator Entry = PlayerStateMap.find(*InPlayerId);
    if (Entry == PlayerStateMap.end())
        return;
    std::vector<unsigned int> Members;
    Entry->second->GetGroupMembers(&Members);
    if (Members.size() > 1)
        pub::Player::RemoveFromGroup(*InPlayerId);
    else
        FailMission(1);
}

// FUN_06f4caa0. Unlike the ctor, the two mission messages are not broadcast.
void FRandomMissionObject::AddGroupMember(unsigned int InPlayerId)
{
    if (PlayerStateMap.find(InPlayerId) != PlayerStateMap.end())
        return;
    if (PlayerStates.empty())
        return;
    if (!PlayerStates[0]->IsGroupMember(InPlayerId))
        return;
    FContentPlayerState* Found = FindContentPlayerState(InPlayerId);
    std::map<unsigned int, FContentPlayerState*>::iterator Entry =
        PlayerStateMap.insert(std::map<unsigned int, FContentPlayerState*>::value_type(InPlayerId, Found))
            .first;
    FContentPlayerState* State = Entry->second;
    PlayerStates.push_back(State);
    // The name local lives to the end of the function.
    std::wstring Name;
    State->GetName(&Name);
    AddPlayerName(Name);
    State->JoinMission(&ControllerId, 0, false, 0);
    GetOrCreatePlayer(State->PlayerId)->SendPlaceholderObjective();
    unsigned int const Target = State->PlayerId;
    {
        // The empty FmtStr dies before the second message.
        FmtStr Empty;
        pub::Player::DisplayMissionMessage(Target, Empty, MISSION_MSG_PRUNE_HISTORY,
                                           false);
    }
    pub::Player::DisplayMissionMessage(Target, MissionOffer, MISSION_MSG_HISTORY, false);
}

// FUN_06f4bf30. Only for the "any state" call (State < 0); every controller event (type 4) is
// answered true. Unordered ElapsedTime / FlagTime compares skip the flag update and keep
// adding frame time. The TU38 body is FUN_06f0f150.
bool FRandomMissionObject::OnStateEvent(SMEventData const* Event, int const& State)
{
    if (PlayerStates.empty())
        return false;
    if (State >= 0)
        return false;
    using pub::Controller::EMessage;
    // A type 4 event's +0x08 int is the controller message id (see HandleMissionMessage); it is
    // read, and cast back to EMessage, only after the type test.
    SMControllerEvent const* Message = static_cast<SMControllerEvent const*>(Event);
    if (Event->get_event_type() == SMET_Controller &&
        static_cast<EMessage>(Message->ControllerId) == EMessage::SystemEnter)
    {
        unsigned int const* Parms = static_cast<unsigned int const*>(Message->DataPtr);
        if (ElapsedTime <= Data->FlagTime)
            UpdatePlayerSystemFlags(Parms[2], Parms[0]);
        return true;
    }
    if (Event->get_event_type() == SMET_Controller &&
        static_cast<EMessage>(Message->ControllerId) == EMessage::SpaceEnter)
    {
        unsigned int const* Parms = static_cast<unsigned int const*>(Message->DataPtr);
        if (PlayerStateMap.find(Parms[1]) != PlayerStateMap.end())
        {
            GetOrCreatePlayer(Parms[1])->ClearObjectives();
            RefreshObjectives(Parms[1]);
        }
        if (ElapsedTime <= Data->FlagTime)
            UpdatePlayerSystemFlags(Parms[1], Parms[0]);
        return true;
    }
    if (Event->get_event_type() == SMET_Controller &&
        static_cast<EMessage>(Message->ControllerId) == EMessage::Heartbeat)
    {
        bool bCount = false;
        if (pub::SinglePlayer() && PlayerState->ShipObject != nullptr)
            bCount = true;
        else if (!pub::SinglePlayer())
            bCount = true;
        if (bCount && ElapsedTime != -1.0f)
        {
            if (!(ElapsedTime >= Data->FlagTime))
            {
                ElapsedTime += *static_cast<float const*>(Message->DataPtr);
            }
            else
            {
                ElapsedTime = -1.0f;
                for (int Index = 0; Index < static_cast<int>(PlayerStates.size()); ++Index)
                    PlayerStates[Index]->SetFlags(PlayerStates[Index]->GetFlags() &
                                                 ~PLAYER_FLAG_MISSION_AREA);
            }
        }
        FMissionObject::HandleMissionMessage(static_cast<EMessage>(Message->ControllerId),
                                             Message->DataPtr);
        return true;
    }
    if (Event->get_event_type() == SMET_Controller &&
        static_cast<EMessage>(Message->ControllerId) == EMessage::AbortMission)
    {
        OnPlayerLeftGroup(static_cast<unsigned int const*>(Message->DataPtr));
        return true;
    }
    if (Event->get_event_type() == SMET_Controller &&
        static_cast<EMessage>(Message->ControllerId) == EMessage::ObjectDestroyed)
    {
        unsigned int const* Parms = static_cast<unsigned int const*>(Message->DataPtr);
        if (PlayerStateMap.find(Parms[3]) == PlayerStateMap.end())
            return true;
        if (DecrementPlayerCount() > 0)
            return true;
        if (pub::SinglePlayer())
            FailMission(2);
        else
            FailMission(3);
        return true;
    }
    if (Event->get_event_type() == SMET_Controller &&
        static_cast<EMessage>(Message->ControllerId) == EMessage::FormationLeaderChanged)
        return true;
    if (Event->get_event_type() == SMET_Controller &&
        static_cast<EMessage>(Message->ControllerId) == EMessage::PlayerLoad)
    {
        unsigned int const* Parms = static_cast<unsigned int const*>(Message->DataPtr);
        if (PlayerStateMap.find(Parms[0]) == PlayerStateMap.end())
            return true;
        RejoinPlayer(Parms[0]);
        return true;
    }
    if (Event->get_event_type() == SMET_Controller &&
        static_cast<EMessage>(Message->ControllerId) == EMessage::GroupMemberJoined)
    {
        AddGroupMember(*static_cast<unsigned int const*>(Message->DataPtr));
        return true;
    }
    if (Event->get_event_type() == SMET_Controller &&
        static_cast<EMessage>(Message->ControllerId) == EMessage::PlayerLogout)
    {
        unsigned int const Leaving = *static_cast<unsigned int const*>(Message->DataPtr);
        if (PlayerStateMap.find(Leaving) != PlayerStateMap.end())
            RemoveMissionPlayer(Leaving, 0xe);
        FMissionObject::HandleMissionMessage(static_cast<EMessage>(Message->ControllerId),
                                             Message->DataPtr);
        return true;
    }
    if (Event->get_event_type() == SMET_Controller &&
        static_cast<EMessage>(Message->ControllerId) == EMessage::GroupMemberLeft)
    {
        unsigned int const Leaving = *static_cast<unsigned int const*>(Message->DataPtr);
        if (PlayerStateMap.find(Leaving) != PlayerStateMap.end())
            RemoveMissionPlayer(Leaving, 1);
        FMissionObject::HandleMissionMessage(static_cast<EMessage>(Message->ControllerId),
                                             Message->DataPtr);
        return true;
    }
    if (Event->get_event_type() == SMET_Controller)
    {
        FMissionObject::HandleMissionMessage(static_cast<EMessage>(Message->ControllerId),
                                             Message->DataPtr);
        return true;
    }
    return false;
}
