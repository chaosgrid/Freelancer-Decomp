// The spawning members of CMissionObject: the NPC ships of a [MsnShip]/[MsnFormation] record and
// the [MsnSolar] solars and [MsnLoot] loot in the player's system, their removal, and the
// registration of a newly created mission NPC.
//
// Retail: Content.dll.

#include "MissionObject.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Guides/Guides.h"
#include "SpaceSupport/ShipFormations.h"
#include "Encounters/Formations.h"
#include "NPCs/FactionProps.h"
#include "NPCs/NpcNames.h"
#include "Comms/Voices.h"
#include "Universe/SystemInfo.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "DACOM/DACOM.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The rotation copied as one block.
    void CopyRotation(Matrix* dest, Matrix const* source)
    {
        *dest = *source;
    }
} // namespace

// Retail: 0x06f15e20
void CMissionObject::SpawnMissionShipGroup(MissionShipGroup* group)
{
    Transform placement;
    placement.rotation = group->Orientation;
    placement.translation = group->Position;
    // Set when the record's formation is unknown; nothing is created then.
    bool noFormation = false;
    std::list<CContentNpcShipParams> blocks;

    std::vector<CMissionShip>::iterator ship = group->Ships.begin();
    for (; ship != group->Ships.end(); ++ship)
    {
        // A default block.
        blocks.push_back(CContentNpcShipParams());
        CContentNpcShipParams* params = &blocks.back();

        NpcNameParams name;

        std::map<unsigned int, MsnNpc>::iterator npcIt = MissionNpcs.find(ship->NpcID.ID);
        if (npcIt == MissionNpcs.end())
        {
            // No such [NPC]: the new block is dropped again (the size test is retail's).
            if (!blocks.empty())
                blocks.pop_back();
            continue;
        }
        MsnNpc* npc = &npcIt->second;

        // The reputation handle of the block. A random name comes from the name tables of the
        // [NPC]'s affiliation; an affiliation with no [FactionProps] has none, and the ship
        // takes the [NPC]'s own name.
        bool randomName = ship->RandomName != 0;
        if (randomName && GetFactionProps(&npc->Affiliation) == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: [MsnShip] %s has random_name, but the affiliation 0x%08x "
                    "of its [NPC] 0x%08x has no [FactionProps]; the ship takes the [NPC]'s name\n",
                    "MissionObjectSpawn.cpp", __LINE__, ship->Nickname.Data, npc->Affiliation,
                    ship->NpcID.ID);
            randomName = false;
        }
        if (randomName)
        {
            // The gender from the [NPC] voice's roles (1, then 2), else from the faction
            // (PickNpcNameGender).
            if (npc->Voice == 0)
            {
                PickNpcNameGender(npc->Affiliation, &name);
            }
            else
            {
                VoiceProperties* voice = FindVoiceProperties(&npc->Voice);
                if (voice == nullptr)
                    PickNpcNameGender(npc->Affiliation, &name);
                else if (voice->SupportsRoles(1))
                    name.Gender = 1;
                else if (voice->SupportsRoles(2))
                    name.Gender = 2;
                else
                    PickNpcNameGender(npc->Affiliation, &name);
            }
            NpcNameRequest request;
            BuildNpcName(npc->Affiliation, &request, &name, false);
            if (params->ReputationHandle != nullptr)
            {
                params->ReputationHandle->Release();
                params->ReputationHandle = nullptr;
            }
            CreateNpcNameReputation(&name, &params->ReputationHandle);
        }
        else
        {
            // From the [NPC] block.
            if (params->ReputationHandle != nullptr)
            {
                params->ReputationHandle->Release();
                params->ReputationHandle = nullptr;
            }
            CreateMsnNpcReputation(npc, &params->ReputationHandle);
        }

        params->Nickname = ship->Nickname.Data;

        // The npc_ship_arch from the mission's own table (NpcShipArchs), else from
        // npcships.ini.
        NpcShipArch* arch = FindNpcShipArch(&npc->NpcShipArch.ID, &NpcShipArchs);
        if (arch != nullptr)
        {
            ApplyNpcShipArch(params, arch, nullptr, nullptr);
        }
        else if (!ApplyNpcShipArchByID(params, &npc->NpcShipArch.ID, nullptr, nullptr))
        {
            // Unknown arch: the block is erased and the ship skipped.
            blocks.pop_back();
            continue;
        }

        params->Voice = npc->Voice;
        params->CommCostume.PartIDs[0] = npc->Appearance.PartIDs[0];
        params->CommCostume.PartIDs[1] = npc->Appearance.PartIDs[1];
        params->CommCostume.PartIDs[2] = npc->Appearance.PartIDs[2];
        params->CommCostume.PartIDs[3] = npc->Appearance.PartIDs[3];
        params->CommCostume.AccessoryCount = npc->Appearance.AccessoryCount;
        for (int index = 0; index < (int)params->CommCostume.AccessoryCount; ++index)
            params->CommCostume.AccessoryIDs[index] = npc->Appearance.AccessoryIDs[index];

        // No head or no voice: the faction's picks with the name's gender.
        if ((npc->Appearance.PartIDs[0] & ID_VALUE_MASK) == 0 || (npc->Voice & ID_VALUE_MASK) == 0)
        {
            CFactionProps* faction = GetFactionProps(&npc->Affiliation);
            if (faction != nullptr)
            {
                if ((npc->Appearance.PartIDs[0] & ID_VALUE_MASK) == 0)
                    faction->PickSpaceCostume(name.Gender, &params->CommCostume);
                if ((npc->Voice & ID_VALUE_MASK) == 0)
                    faction->PickVoice((unsigned int)name.Gender, &params->Voice);
            }
        }

        Transform local;
        TransformSetIdentity(local);
        if (group->RelPos == 0)
        {
            local.rotation = group->Orientation;
            local.translation = group->Position;
        }
        else
        {
            // The anchor: the player's ship or the NPC named by rel_pos; identity and zero when
            // there is none.
            Transform anchor;
            TransformSetIdentity(anchor);
            CContentSpaceObj* anchorObject = nullptr;
            if (_stricmp(group->RelPosObj.Data, "Player") == 0)
            {
                if (FindContentPlayerState(PlayerID) != nullptr)
                    anchorObject = PlayerState->GetShipObject();
            }
            else
            {
                anchorObject = FindNpcByName(&group->RelPosObj);
            }
            if (anchorObject != nullptr)
            {
                Vector anchorPosition;
                anchorObject->GetPosition(&anchorPosition);
                anchor.translation = anchorPosition;
                Matrix anchorOrientation;
                anchorObject->GetOrientation(&anchorOrientation);
                CopyRotation(&anchor.rotation, &anchorOrientation);
            }

            if (group->OrientationFlag == 0)
            {
                // Placed at the heading / range, facing away from the anchor.
                PlaceFacingAnchor(&anchor, &group->RelPosHeading, &group->RelPosRange, &local);
            }
            else
            {
                // The position only; the rotation stays identity.
                Vector offset;
                offset.x = (float)(std::cos((double)group->RelPosHeading) *
                                              group->RelPosRange);
                offset.y = 0.0f;
                offset.z = (float)(-(std::sin((double)group->RelPosHeading) *
                                                group->RelPosRange));
                Vector position;
                ContentMathEngine()->TransformXform(position, anchor, offset);
                local.translation = position;
            }
        }

        // A ship with a positive radius is moved to an empty spot when its
        // position is taken.
        if (FindContentPlayerState(PlayerID) != nullptr)
        {
            CSystemInfo* playerSystem = PlayerState->GetSystemRecord();
            if (playerSystem != nullptr && ship->Radius > 0.0f)
            {
                unsigned int systemID = playerSystem->GetSystemID();
                Vector position;
                position = local.translation;
                bool empty = true;
                pub::SpaceObj::IsPosEmpty(systemID, position, ship->Radius, empty);
                if (!empty)
                {
                    Transform base;
                    base.rotation = local.rotation;
                    base.translation = position;
                    pub::SpaceObj::PosSelectionType const selection = pub::SpaceObj::POS_SEL_3D_VOLUME;
                    pub::SpaceObj::GetEmptyPos(systemID, base, ship->Radius, ship->Radius, selection,
                                               position);
                    local.translation = position;
                }
            }
        }

        // The first ship's placement becomes the formation's.
        if (ship == group->Ships.begin())
            placement = local;

        params->Position = local.translation;
        params->Orientation = local.rotation;
        params->CreationType = NPC_CREATION_MISSION;
        params->ControllerID = ControllerID;
        params->LabelIDs = ship->LabelIDs;
        params->DockIndex = group->ArrivalDockIndex;
        params->Cargo.clear();
        std::vector<MissionShipCargo>::iterator cargo = ship->Cargo.begin();
        for (; cargo != ship->Cargo.end(); ++cargo)
        {
            pub::SpaceObj::CargoDesc desc;
            desc.GoodID = cargo->GoodID;
            desc.Count = (unsigned int)cargo->Count;
            params->Cargo.push_back(desc);
        }
        params->Priority = ship->Priority;
        params->HitPoints = ship->HitPoints;

        // The first mission ship slot of that nickname takes this slot's jumper flag.
        CMissionShip* named = FindMissionShip(&params->Nickname);
        if (named != nullptr)
            named->Jumper = ship->Jumper;

        // "init_objectives": the [ObjList]'s directives (ObjLists).
        std::map<unsigned int, MissionDirectiveList>::iterator objList =
            ObjLists.find(ship->InitObjectives.ID);
        if (objList != ObjLists.end())
            params->Directives = objList->second;

        // "init_metabehavior": the directives are dropped and the [MetaBehavior]'s first
        // object becomes the block's guide description. Retail reads the first node's value
        // without an empty test.
        std::map<unsigned int, MissionMetaBehaviorList>::iterator meta =
            MetaBehaviors.find(ship->InitMetaBehavior.ID);
        if (!(meta != MetaBehaviors.end()))
            continue;

        params->Directives.Clear();
        CGuideDescBase* desc = meta->second.Items.front();
        if (params->GuideDesc == desc)
            continue;

        if (params->GuideDesc != nullptr)
        {
            params->GuideDesc->Release();
            params->GuideDesc = nullptr;
        }
        params->GuideDesc = desc;
        if (desc != nullptr)
            desc->AddRef();
    }

    // A named formation lays the blocks out around the placement (the formation is looked up
    // twice, as in the original); an unknown one stops the creation.
    if (!group->Formation.IsEmpty())
    {
        if (FindFormation(&group->Formation.ID) != nullptr)
            PlaceFormationBlocks(&blocks, FindFormation(&group->Formation.ID), &placement);
        else
            noFormation = true;
    }

    // The dock target: the record's ArrivalObjID, or the "arrival_obj" solar.
    unsigned int dockTarget = group->ArrivalObjID;
    if (group->ArrivalObj.Length != 0)
        dockTarget = GetSolarID(&group->ArrivalObj);

    // CreateNpcShips in the record's system, else in the player's.
    if (group->System != nullptr)
    {
        if (!noFormation)
            group->System->CreateNpcShips(&blocks, dockTarget, nullptr);
    }
    else if (FindContentPlayerState(PlayerID) != nullptr)
    {
        CSystemInfo* playerSystem = PlayerState->GetSystemRecord();
        if (playerSystem != nullptr && !noFormation)
            playerSystem->CreateNpcShips(&blocks, dockTarget, nullptr);
    }
}

// Retail: 0x06f169a0
bool CMissionObject::SpawnMissionSolarRecord(MissionSolar* solar)
{
    if (FindContentPlayerState(PlayerID) == nullptr)
        return false;
    CSystemInfo* system = PlayerState->GetSystemRecord();
    if (system == nullptr)
        return false;

    // The SolarInfo template.
    pub::SpaceObj::SolarInfo info;
    std::memset(&info, 0, sizeof(info));
    info.Orientation.e[0][0] = 1.0f;
    info.Orientation.e[1][1] = 1.0f;
    info.Orientation.e[2][2] = 1.0f;
    info.VibeGroupID = -1;
    info.VisitValue = 1;
    info.HitPts = -1;

    // The record's id is its nickname id.
    CSystemInfo* playerSystem = PlayerState->GetSystemRecord();
    std::strcpy(info.Nickname, solar->Nickname.Data);
    solar->SpaceObjID = pub::GetNicknameID(info.Nickname);
    info.ControllerID = ControllerID;
    info.SolarArchID = solar->ArchetypeID;
    info.SystemID = playerSystem != nullptr ? playerSystem->GetSystemID() : 0;

    // A solar with a positive radius whose record position is taken moves to an empty spot.
    // As in the original, the gender starts as the system record pointer, or as
    // POS_SEL_3D_VOLUME after the GetEmptyPos branch. PickGender overwrites it only when the
    // faction has voices, so otherwise PickSpaceCostume compares this leftover (a heap pointer
    // or 3) with the costume genders (0/1/2) and never matches.
    int genderSlot = (int)reinterpret_cast<uintptr_t>(system);
    Vector position = solar->Position;
    if (playerSystem != nullptr && solar->Radius > 0.0f)
    {
        unsigned int const systemID = system->GetSystemID();
        bool empty = true;
        pub::SpaceObj::IsPosEmpty(systemID, solar->Position, solar->Radius, empty);
        if (!empty)
        {
            Transform base;
            base.rotation = solar->Orientation;
            base.translation = solar->Position;
            pub::SpaceObj::PosSelectionType const selection = pub::SpaceObj::POS_SEL_3D_VOLUME;
            genderSlot = (int)selection;
            pub::SpaceObj::GetEmptyPos(systemID, base, solar->Radius, solar->Radius, selection,
                                       position);
        }
    }

    info.Position = position;
    info.LoadoutID = solar->LoadoutID;
    info.VibeGroupID = (int)solar->VibeGroupID;
    info.Orientation = solar->Orientation;
    info.DockingBaseID = solar->BaseID;
    info.VisitValue = solar->Visit;
    info.CostumeHead = solar->SpaceCostume.PartIDs[0];
    info.CostumeBody = solar->SpaceCostume.PartIDs[1];
    info.CostumeLeftHand = solar->SpaceCostume.PartIDs[2];
    info.CostumeRightHand = solar->SpaceCostume.PartIDs[3];
    info.CostumeAccessoryCount = (int)solar->SpaceCostume.AccessoryCount;
    for (int index = 0; index < info.CostumeAccessoryCount; ++index)
        info.CostumeAccessory[index] = solar->SpaceCostume.AccessoryIDs[index];
    info.VoiceID = solar->VoiceID;

    {
        FmtStr empty;
        pub::Reputation::Alloc(info.VibeGroupID, solar->Name, empty);
    }
    pub::Reputation::SetAffiliation(info.VibeGroupID, solar->Faction);

    // No head or no voice: the faction's picks, starting from genderSlot (see above).
    if ((solar->SpaceCostume.PartIDs[0] & ID_VALUE_MASK) == 0 || (solar->VoiceID & ID_VALUE_MASK) == 0)
    {
        CFactionProps* faction = GetFactionProps(&solar->Faction);
        if (faction != nullptr)
        {
            int gender = genderSlot;
            faction->PickGender(&gender);
            if ((solar->SpaceCostume.PartIDs[0] & ID_VALUE_MASK) == 0)
            {
                // The original passes info's costume fields as a Costume; the pick writes it
                // only on success, so the copy round trip leaves info as it was otherwise.
                Costume infoCostume;
                infoCostume.PartIDs[0] = info.CostumeHead;
                infoCostume.PartIDs[1] = info.CostumeBody;
                infoCostume.PartIDs[2] = info.CostumeLeftHand;
                infoCostume.PartIDs[3] = info.CostumeRightHand;
                for (int index = 0; index < 8; ++index)
                    infoCostume.AccessoryIDs[index] = info.CostumeAccessory[index];
                infoCostume.AccessoryCount = (unsigned int)info.CostumeAccessoryCount;
                faction->PickSpaceCostume(gender, &infoCostume);
                info.CostumeHead = infoCostume.PartIDs[0];
                info.CostumeBody = infoCostume.PartIDs[1];
                info.CostumeLeftHand = infoCostume.PartIDs[2];
                info.CostumeRightHand = infoCostume.PartIDs[3];
                info.CostumeAccessoryCount = (int)infoCostume.AccessoryCount;
                for (int index = 0; index < 8; ++index)
                    info.CostumeAccessory[index] = infoCostume.AccessoryIDs[index];
            }
            if ((solar->VoiceID & ID_VALUE_MASK) == 0)
                faction->PickVoice((unsigned int)gender, &info.VoiceID);
        }
    }

    if (pub::SpaceObj::CreateSolar(solar->SpaceObjID, info) != 0)
        return false;

    pub::AI::CSetPersonalityParams op;
    op.StateGraphID = pub::StateGraph::GetStateGraph("NOTHING", pub::StateGraph::LEADER);
    op.DirectiveCallbackObject = nullptr;
    op.ContentCallbackObject = nullptr;
    if (solar->Pilot != 0)
    {
        op.SetPersonality = 1;
        op.Value = solar->PilotPersonality;
    }
    pub::AI::SubmitState(solar->SpaceObjID, &op);
    solar->Spawned = 1;

    std::list<unsigned int>::iterator label = solar->LabelIDs.begin();
    for (; label != solar->LabelIDs.end(); ++label)
        LabelObjects.insert(std::make_pair(*label, solar->SpaceObjID));

    // [Invulnerables] rows of this nickname (strcmp).
    std::list<MissionInvulnerable>::iterator invIt = Invulnerables.begin();
    for (; invIt != Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(solar->Nickname.Data, invIt->Nickname.Data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(solar->SpaceObjID, true, invIt->PlayerCanDamage != 0, invIt->MaxHPLoss);
    }

    // [Decloaked] rows of this nickname.
    std::list<FixedString<0x30>>::iterator decIt = DecloakedNames.begin();
    for (; decIt != DecloakedNames.end(); ++decIt)
    {
        if (std::strcmp(solar->Nickname.Data, decIt->Data) != 0)
            continue;
        pub::SpaceObj::EQInfo equipInfo;
        std::memset(&equipInfo, 0, sizeof(equipInfo));
        equipInfo.Type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        equipInfo.EquipID = 0;
        pub::SpaceObj::ActivateEquipment(solar->SpaceObjID, &equipInfo);
    }

    // A [MarkObj] name equal to the nickname.
    std::list<FixedString<0x30>>::iterator markIt = MarkObjNames.begin();
    for (; markIt != MarkObjNames.end(); ++markIt)
    {
        if (std::strcmp(markIt->Data, solar->Nickname.Data) == 0)
            break;
    }
    if (markIt != MarkObjNames.end())
        pub::Player::MarkObj(PlayerID, solar->SpaceObjID, 1);

    playerSystem->AddMissionObject(solar->SpaceObjID);
    return true;
}

// Retail: 0x06f16fa0
void CMissionObject::SpawnMissionLoot(MissionLoot* loot)
{
    if (FindContentPlayerState(PlayerID) == nullptr)
        return;
    if (PlayerState->GetSystemRecord() == nullptr)
        return;

    loot->Info.SystemID = PlayerState->GetSystemRecord()->GetSystemID();
    loot->Info.CanAITractor = 0;
    loot->Info.Mission = loot->CannotJettison;

    int result;
    if (loot->RelPos != 0)
    {
        // The anchor; none: nothing is created.
        unsigned int const anchor = GetLabelObjectID(&loot->RelPosObj);
        if ((anchor & ID_VALUE_MASK) == 0)
            return;
        Vector anchorPosition;
        Matrix anchorOrientation;
        if (pub::SpaceObj::GetLocation(anchor, anchorPosition, anchorOrientation) != 0)
            return;
        loot->Info.Position.x = anchorPosition.x + loot->RelPosOffset.x;
        loot->Info.Position.y = anchorPosition.y + loot->RelPosOffset.y;
        loot->Info.Position.z = anchorPosition.z + loot->RelPosOffset.z;
        result = pub::SpaceObj::CreateLoot(loot->SpaceObjID, loot->Info);
    }
    else
    {
        result = pub::SpaceObj::CreateLoot(loot->SpaceObjID, loot->Info);
    }
    if (result != 0)
        return;

    loot->Spawned = 1;
    std::list<unsigned int>::iterator label = loot->LabelIDs.begin();
    for (; label != loot->LabelIDs.end(); ++label)
        LabelObjects.insert(std::make_pair(*label, loot->SpaceObjID));

    std::list<MissionInvulnerable>::iterator invIt = Invulnerables.begin();
    for (; invIt != Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(loot->Nickname.Data, invIt->Nickname.Data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(loot->SpaceObjID, true, invIt->PlayerCanDamage != 0, invIt->MaxHPLoss);
    }
}

// Retail: 0x06f171e0
bool CMissionObject::SpawnMissionSolar(FixedString<0x30> const* name, Transform const* placement)
{
    bool result = false;
    std::list<MissionSolar>::iterator solar = MissionSolars.begin();
    for (; solar != MissionSolars.end(); ++solar)
    {
        // Every record of that nickname, not only the first.
        if (_stricmp(solar->Nickname.Data, name->Data) != 0)
            continue;
        // A given placement replaces the record's transform for the spawn only.
        Vector const savedPosition = solar->Position;
        Matrix const savedOrientation = solar->Orientation;
        if (placement != nullptr)
        {
            solar->Position = placement->translation;
            solar->Orientation = placement->rotation;
        }
        result = SpawnMissionSolarRecord(&*solar);
        solar->Position = savedPosition;
        solar->Orientation = savedOrientation;
    }
    return result;
}

// The cached player state is not null-tested.
// Retail: 0x06f171a0
void CMissionObject::DestroyMissionObjects()
{
    std::list<MissionSolar>::iterator it = MissionSolars.begin();
    for (; it != MissionSolars.end(); ++it)
        it->Spawned = 0;
    CSystemInfo* system = PlayerState->GetSystemRecord();
    if (system != nullptr)
        system->DestroyMissionObjects();
}

// The NPC goes into NpcObjects; its [Invulnerables] and [Decloaked] rows are applied.
void CMissionObject::RegisterNpc(CContentNpcShip* const* npcParms)
{
    CContentNpcShip* npc = *npcParms;
    unsigned int npcID = npc->SpaceObjID;
    NpcObjects.emplace(npcID, npc);

    std::list<MissionInvulnerable>::iterator invIt = Invulnerables.begin();
    for (; invIt != Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(npc->Nickname.Data, invIt->Nickname.Data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(npcID, true, invIt->PlayerCanDamage != 0, invIt->MaxHPLoss);
    }

    std::list<FixedString<0x30>>::iterator decIt = DecloakedNames.begin();
    for (; decIt != DecloakedNames.end(); ++decIt)
    {
        if (std::strcmp(npc->Nickname.Data, decIt->Data) != 0)
            continue;
        pub::SpaceObj::EQInfo equipInfo;
        std::memset(&equipInfo, 0, sizeof(equipInfo));
        equipInfo.Type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        equipInfo.EquipID = 0;
        pub::SpaceObj::ActivateEquipment(npcID, &equipInfo);
    }
}
