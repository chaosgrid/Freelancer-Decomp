// The spawning members of CMissionObject: the NPC ships of a [MsnShip]/[MsnFormation] record and
// the [MsnSolar] solars and [MsnLoot] loot in the player's system, their removal, and the
// registration of a newly created mission NPC.
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

#include "MissionObject.h"

#include "Core/ContentInternal.h"    // ID_VALUE_MASK, ContentMathEngine, PlaceFacingAnchor
#include "Core/ContentPlayerState.h"
#include "Guides/Guides.h"             // CGuideDescBase / CMetaBehavior (init_metabehavior)
#include "SpaceSupport/ShipFormations.h"    // PlaceFormationBlocks (TU53 FUN_06f66c80)
#include "Encounters/Formations.h"         // FindFormation (TU31 FUN_06efd1a0)
#include "NPCs/FactionProps.h"       // GetFactionProps (TU48 FUN_06f50650)
#include "NPCs/NpcNames.h"           // TU42 NPC names (FUN_06f319b0 / 06f319d0 / 06f31910 / 06f31d40)
#include "Comms/Voices.h"            // FindVoiceProperties (FUN_06fa6e50)
#include "Universe/SystemInfo.h"         // CSystemInfo::SystemId (+0x48)
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h" // pub::StateGraph::GetStateGraph
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The 9 dwords of a rotation copied as one block.
    void CopyRotation(Matrix* dest, Matrix const* source)
    {
        *dest = *source;
    }
} // namespace

// FUN_06f15e20.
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
        // A default block (FUN_06f33500).
        blocks.push_back(CContentNpcShipParams());
        CContentNpcShipParams* params = &blocks.back();

        NpcNameParams name;

        std::map<unsigned int, MsnNpc>::iterator npcIt = m_MissionNpcs.find(ship->NpcID.ID);
        if (npcIt == m_MissionNpcs.end())
        {
            // No such [NPC]: the new block is dropped again (the size test is retail's).
            if (!blocks.empty())
                blocks.pop_back();
            continue;
        }
        MsnNpc* npc = &npcIt->second;

        // The reputation handle of the block.
        if (ship->RandomName != 0)
        {
            // The gender from the [NPC] voice's roles (1, then 2), else from the faction
            // (FUN_06f319b0).
            if (npc->Voice == 0)
            {
                PickNpcNameGender(npc->Affiliation, &name);
            }
            else
            {
                VoiceProperties* voice = FindVoiceProperties(&npc->Voice);  // FUN_06fa6e50
                if (voice == nullptr)
                    PickNpcNameGender(npc->Affiliation, &name);
                else if (voice->SupportsRoles(1))                             // FUN_06fa6e30
                    name.Gender = 1;
                else if (voice->SupportsRoles(2))
                    name.Gender = 2;
                else
                    PickNpcNameGender(npc->Affiliation, &name);
            }
            // BuildNpcName = FUN_06f319d0, CreateNpcNameReputation = FUN_06f31910.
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
            // From the [NPC] block (FUN_06f31d40).
            if (params->ReputationHandle != nullptr)
            {
                params->ReputationHandle->Release();
                params->ReputationHandle = nullptr;
            }
            CreateMsnNpcReputation(npc, &params->ReputationHandle);
        }

        params->Nickname = ship->Nickname.Data;

        // The npc_ship_arch from the mission's own table (+0x198, FUN_06f32480 +
        // FUN_06f348f0), else from npcships.ini (FUN_06f34a40).
        NpcShipArch* arch = FindNpcShipArch(&npc->NpcShipArch.ID, &m_NpcShipArchs);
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

        // No head or no voice: the faction's picks (costume FUN_06f4f430, voice FUN_06f4f620)
        // with the name's gender.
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
                if (FindContentPlayerState(m_PlayerID) != nullptr)
                    anchorObject = m_PlayerState->GetShipObject();
            }
            else
            {
                anchorObject = FindNpcByName(&group->RelPosObj);
            }
            if (anchorObject != nullptr)
            {
                // FUN_06eb70f0 / FUN_06eb7130.
                Vector anchorPosition;
                anchorObject->GetPosition(&anchorPosition);
                anchor.translation = anchorPosition;
                Matrix anchorOrientation;
                anchorObject->GetOrientation(&anchorOrientation);
                CopyRotation(&anchor.rotation, &anchorOrientation);
            }

            if (group->OrientationFlag == 0)
            {
                // FUN_06f243d0: placed at the heading / range, facing away from the anchor.
                PlaceFacingAnchor(&anchor, &group->RelPosHeading, &group->RelPosRange, &local);
            }
            else
            {
                // The position only (TransformXform is slot +0x28); the rotation stays
                // identity.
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

        // A ship with a positive radius (DAT_06fb444c) is moved to an empty spot when its
        // position is taken.
        if (FindContentPlayerState(m_PlayerID) != nullptr)
        {
            CSystemInfo* playerSystem = m_PlayerState->GetSystemRecord();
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
        params->ControllerID = m_ControllerID;
        params->LabelIDs = ship->LabelIDs;
        params->DockIndex = group->ArrivalDockIndex;
        // Retail assigns the vector inline (same 8-byte pairs).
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

        // "init_objectives": the [ObjList]'s directives (+0x100; FUN_06f20230 inlined).
        std::map<unsigned int, MissionDirectiveList>::iterator objList =
            m_ObjLists.find(ship->InitObjectives.ID);
        if (objList != m_ObjLists.end())
            params->Directives = objList->second;

        // "init_metabehavior": the directives are dropped and the [MetaBehavior]'s first
        // object becomes the block's guide description. Retail reads the first node's value
        // without an empty test.
        std::map<unsigned int, MissionMetaBehaviorList>::iterator meta =
            m_MetaBehaviors.find(ship->InitMetaBehavior.ID);
        if (!(meta != m_MetaBehaviors.end()))
            continue;

        params->Directives.Clear();                                         // FUN_06ed2a00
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

    // A named formation lays the blocks out around the placement (FUN_06f66c80; retail looks
    // the formation up twice); an unknown one stops the creation.
    if (!group->Formation.IsEmpty())
    {
        if (FindFormation(&group->Formation.ID) != nullptr)
            PlaceFormationBlocks(&blocks, FindFormation(&group->Formation.ID), &placement);
        else
            noFormation = true;
    }

    // The dock target: the record's +0xdc, or the "arrival_obj" solar.
    unsigned int dockTarget = group->ArrivalObjID;
    if (group->ArrivalObj.Length != 0)
        dockTarget = GetSolarID(&group->ArrivalObj);

    // CreateNpcShips (TU58 FUN_06f73810) in the record's system, else in the player's.
    if (group->System != nullptr)
    {
        if (!noFormation)
            group->System->CreateNpcShips(&blocks, dockTarget, nullptr);
    }
    else if (FindContentPlayerState(m_PlayerID) != nullptr)
    {
        CSystemInfo* playerSystem = m_PlayerState->GetSystemRecord();
        if (playerSystem != nullptr && !noFormation)
            playerSystem->CreateNpcShips(&blocks, dockTarget, nullptr);
    }
}

// FUN_06f169a0.
bool CMissionObject::SpawnMissionSolarRecord(MissionSolar* solar)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return false;
    CSystemInfo* system = m_PlayerState->GetSystemRecord();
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
    CSystemInfo* playerSystem = m_PlayerState->GetSystemRecord();
    std::strcpy(info.Nickname, solar->Nickname.Data);
    solar->SpaceObjID = pub::GetNicknameID(info.Nickname);
    info.ControllerID = m_ControllerID;
    info.SolarArchID = solar->ArchetypeID;
    info.SystemID = playerSystem != nullptr ? playerSystem->GetSystemID() : 0;

    // A solar with a positive radius whose record position is taken moves to an empty spot.
    // Retail quirk: the gender slot below shares its stack dword with System, and the
    // GetEmptyPos branch stores its PosSelectionType 3 there. PickGender (FUN_06f4f7c0)
    // overwrites it only when the faction has voices, so otherwise PickSpaceCostume compares
    // this leftover (a heap pointer or 3) with the costume genders (0/1/2) and never matches.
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

    // No head or no voice: the faction's picks, starting from GenderSlot (see above).
    if ((solar->SpaceCostume.PartIDs[0] & ID_VALUE_MASK) == 0 || (solar->VoiceID & ID_VALUE_MASK) == 0)
    {
        CFactionProps* faction = GetFactionProps(&solar->Faction);
        if (faction != nullptr)
        {
            int gender = genderSlot;
            faction->PickGender(&gender);
            if ((solar->SpaceCostume.PartIDs[0] & ID_VALUE_MASK) == 0)
            {
                // Retail passes &Info+0x40, which is laid out as a Costume; the pick writes it
                // only on success, so the copy round trip leaves Info as it was otherwise.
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
        m_LabelObjects.insert(std::make_pair(*label, solar->SpaceObjID));

    // [Invulnerables] rows of this nickname (strcmp).
    std::list<MissionInvulnerable>::iterator invIt = m_Invulnerables.begin();
    for (; invIt != m_Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(solar->Nickname.Data, invIt->Nickname.Data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(solar->SpaceObjID, true, invIt->PlayerCanDamage != 0, invIt->MaxHPLoss);
    }

    // [Decloaked] rows of this nickname.
    std::list<FixedString<0x30>>::iterator decIt = m_DecloakedNames.begin();
    for (; decIt != m_DecloakedNames.end(); ++decIt)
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
    std::list<FixedString<0x30>>::iterator markIt = m_MarkObjNames.begin();
    for (; markIt != m_MarkObjNames.end(); ++markIt)
    {
        if (std::strcmp(markIt->Data, solar->Nickname.Data) == 0)
            break;
    }
    if (markIt != m_MarkObjNames.end())
        pub::Player::MarkObj(m_PlayerID, solar->SpaceObjID, 1);

    // AddMissionObject = FUN_06f743e0.
    playerSystem->AddMissionObject(solar->SpaceObjID);
    return true;
}

// FUN_06f16fa0.
void CMissionObject::SpawnMissionLoot(MissionLoot* loot)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    if (m_PlayerState->GetSystemRecord() == nullptr)
        return;

    loot->Info.SystemID = m_PlayerState->GetSystemRecord()->GetSystemID();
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
        m_LabelObjects.insert(std::make_pair(*label, loot->SpaceObjID));

    std::list<MissionInvulnerable>::iterator invIt = m_Invulnerables.begin();
    for (; invIt != m_Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(loot->Nickname.Data, invIt->Nickname.Data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(loot->SpaceObjID, true, invIt->PlayerCanDamage != 0, invIt->MaxHPLoss);
    }
}

// FUN_06f171e0.
bool CMissionObject::SpawnMissionSolar(FixedString<0x30> const* name, Transform const* placement)
{
    bool result = false;
    std::list<MissionSolar>::iterator solar = m_MissionSolars.begin();
    for (; solar != m_MissionSolars.end(); ++solar)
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

// FUN_06f171a0 (TU58 FUN_06f746f0). The cached player state is not null-tested.
void CMissionObject::DestroyMissionObjects()
{
    std::list<MissionSolar>::iterator it = m_MissionSolars.begin();
    for (; it != m_MissionSolars.end(); ++it)
        it->Spawned = 0;
    CSystemInfo* system = m_PlayerState->GetSystemRecord();
    if (system != nullptr)
        system->DestroyMissionObjects();
}

// The prefix of FUN_06f14780.
void CMissionObject::RegisterNpc(CContentNpcShip* const* npcParms)
{
    CContentNpcShip* npc = *npcParms;
    unsigned int npcID = npc->GetSpaceObjID();
    m_NpcObjects.emplace(npcID, npc);

    std::list<MissionInvulnerable>::iterator invIt = m_Invulnerables.begin();
    for (; invIt != m_Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(npc->GetNickname().Data, invIt->Nickname.Data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(npcID, true, invIt->PlayerCanDamage != 0, invIt->MaxHPLoss);
    }

    std::list<FixedString<0x30>>::iterator decIt = m_DecloakedNames.begin();
    for (; decIt != m_DecloakedNames.end(); ++decIt)
    {
        if (std::strcmp(npc->GetNickname().Data, decIt->Data) != 0)
            continue;
        pub::SpaceObj::EQInfo equipInfo;
        std::memset(&equipInfo, 0, sizeof(equipInfo));
        equipInfo.Type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        equipInfo.EquipID = 0;
        pub::SpaceObj::ActivateEquipment(npcID, &equipInfo);
    }
}
