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

namespace
{
    // The 9 dwords of a rotation copied as one block.
    void CopyRotation(Matrix* dest, Matrix const* source)
    {
        *dest = *source;
    }
}

// FUN_06f15e20.
void CMissionObject::SpawnMissionShipGroup(MissionShipGroup* group)
{
    Transform placement;
    placement.rotation = group->orientation;
    placement.translation = group->position;
    // Set when the record's formation is unknown; nothing is created then.
    bool noFormation = false;
    std::list<CContentNpcShipParams> blocks;

    std::vector<CMissionShip>::iterator ship = group->ships.begin();
    for (; ship != group->ships.end(); ++ship)
    {
        // A default block (FUN_06f33500).
        blocks.push_back(CContentNpcShipParams());
        CContentNpcShipParams* params = &blocks.back();

        NpcNameParams name;

        std::map<unsigned int, MsnNpc>::iterator npcIt = m_MissionNpcs.find(ship->m_NpcID.m_ID);
        if (npcIt == m_MissionNpcs.end())
        {
            // No such [NPC]: the new block is dropped again (the size test is retail's).
            if (!blocks.empty())
                blocks.pop_back();
            continue;
        }
        MsnNpc* npc = &npcIt->second;

        // The reputation handle of the block.
        if (ship->m_RandomName != 0)
        {
            // The gender from the [NPC] voice's roles (1, then 2), else from the faction
            // (FUN_06f319b0).
            if (npc->voice == 0)
            {
                PickNpcNameGender(npc->affiliation, &name);
            }
            else
            {
                VoiceProperties* voice = FindVoiceProperties(&npc->voice);  // FUN_06fa6e50
                if (voice == nullptr)
                    PickNpcNameGender(npc->affiliation, &name);
                else if (voice->SupportsRoles(1))                             // FUN_06fa6e30
                    name.gender = 1;
                else if (voice->SupportsRoles(2))
                    name.gender = 2;
                else
                    PickNpcNameGender(npc->affiliation, &name);
            }
            // BuildNpcName = FUN_06f319d0, CreateNpcNameReputation = FUN_06f31910.
            NpcNameRequest request;
            BuildNpcName(npc->affiliation, &request, &name, false);
            if (params->m_ReputationHandle != nullptr)
            {
                params->m_ReputationHandle->Release();
                params->m_ReputationHandle = nullptr;
            }
            CreateNpcNameReputation(&name, &params->m_ReputationHandle);
        }
        else
        {
            // From the [NPC] block (FUN_06f31d40).
            if (params->m_ReputationHandle != nullptr)
            {
                params->m_ReputationHandle->Release();
                params->m_ReputationHandle = nullptr;
            }
            CreateMsnNpcReputation(npc, &params->m_ReputationHandle);
        }

        params->m_Nickname = ship->m_Nickname.data;

        // The npc_ship_arch from the mission's own table (+0x198, FUN_06f32480 +
        // FUN_06f348f0), else from npcships.ini (FUN_06f34a40).
        NpcShipArch* arch = FindNpcShipArch(&npc->npcShipArch.m_ID, &m_NpcShipArchs);
        if (arch != nullptr)
        {
            ApplyNpcShipArch(params, arch, nullptr, nullptr);
        }
        else if (!ApplyNpcShipArchByID(params, &npc->npcShipArch.m_ID, nullptr, nullptr))
        {
            // Unknown arch: the block is erased and the ship skipped.
            blocks.pop_back();
            continue;
        }

        params->m_Voice = npc->voice;
        params->m_CommCostume.m_PartIDs[0] = npc->appearance.m_PartIDs[0];
        params->m_CommCostume.m_PartIDs[1] = npc->appearance.m_PartIDs[1];
        params->m_CommCostume.m_PartIDs[2] = npc->appearance.m_PartIDs[2];
        params->m_CommCostume.m_PartIDs[3] = npc->appearance.m_PartIDs[3];
        params->m_CommCostume.m_AccessoryCount = npc->appearance.m_AccessoryCount;
        for (int index = 0; index < (int)params->m_CommCostume.m_AccessoryCount; ++index)
            params->m_CommCostume.m_AccessoryIDs[index] = npc->appearance.m_AccessoryIDs[index];

        // No head or no voice: the faction's picks (costume FUN_06f4f430, voice FUN_06f4f620)
        // with the name's gender.
        if ((npc->appearance.m_PartIDs[0] & ID_VALUE_MASK) == 0 || (npc->voice & ID_VALUE_MASK) == 0)
        {
            CFactionProps* faction = GetFactionProps(&npc->affiliation);
            if (faction != nullptr)
            {
                if ((npc->appearance.m_PartIDs[0] & ID_VALUE_MASK) == 0)
                    faction->PickSpaceCostume(name.gender, &params->m_CommCostume);
                if ((npc->voice & ID_VALUE_MASK) == 0)
                    faction->PickVoice((unsigned int)name.gender, &params->m_Voice);
            }
        }

        Transform local;
        TransformSetIdentity(local);
        if (group->relPos == 0)
        {
            local.rotation = group->orientation;
            local.translation = group->position;
        }
        else
        {
            // The anchor: the player's ship or the NPC named by rel_pos; identity and zero when
            // there is none.
            Transform anchor;
            TransformSetIdentity(anchor);
            CContentSpaceObj* anchorObject = nullptr;
            if (_stricmp(group->relPosObj.data, "Player") == 0)
            {
                if (FindContentPlayerState(m_PlayerID) != nullptr)
                    anchorObject = m_PlayerState->m_ShipObject;
            }
            else
            {
                anchorObject = FindNpcByName(&group->relPosObj);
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

            if (group->orientationFlag == 0)
            {
                // FUN_06f243d0: placed at the heading / range, facing away from the anchor.
                PlaceFacingAnchor(&anchor, &group->relPosHeading, &group->relPosRange, &local);
            }
            else
            {
                // The position only (TransformXform is slot +0x28); the rotation stays
                // identity.
                Vector offset;
                offset.x = (float)(std::cos((double)group->relPosHeading) *
                                              group->relPosRange);
                offset.y = 0.0f;
                offset.z = (float)(-(std::sin((double)group->relPosHeading) *
                                                group->relPosRange));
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
            if (playerSystem != nullptr && ship->m_Radius > 0.0f)
            {
                unsigned int systemID = playerSystem->m_SystemID;
                Vector position;
                position = local.translation;
                bool empty = true;
                pub::SpaceObj::IsPosEmpty(systemID, position, ship->m_Radius, empty);
                if (!empty)
                {
                    Transform base;
                    base.rotation = local.rotation;
                    base.translation = position;
                    pub::SpaceObj::PosSelectionType const selection = pub::SpaceObj::POS_SEL_3D_VOLUME;
                    pub::SpaceObj::GetEmptyPos(systemID, base, ship->m_Radius, ship->m_Radius, selection,
                                               position);
                    local.translation = position;
                }
            }
        }

        // The first ship's placement becomes the formation's.
        if (ship == group->ships.begin())
            placement = local;

        params->m_Position = local.translation;
        params->m_Orientation = local.rotation;
        params->m_CreationType = NPC_CREATION_MISSION;
        params->m_ControllerID = m_ControllerID;
        params->m_LabelIDs = ship->m_LabelIDs;
        params->m_DockIndex = group->arrivalDockIndex;
        // Retail assigns the vector inline (same 8-byte pairs).
        params->m_Cargo.clear();
        std::vector<MissionShipCargo>::iterator cargo = ship->m_Cargo.begin();
        for (; cargo != ship->m_Cargo.end(); ++cargo)
        {
            pub::SpaceObj::CargoDesc desc;
            desc.goodID = cargo->goodID;
            desc.count = (unsigned int)cargo->count;
            params->m_Cargo.push_back(desc);
        }
        params->m_Priority = ship->m_Priority;
        params->m_HitPoints = ship->m_HitPoints;

        // The first mission ship slot of that nickname takes this slot's jumper flag.
        CMissionShip* named = FindMissionShip(&params->m_Nickname);
        if (named != nullptr)
            named->m_Jumper = ship->m_Jumper;

        // "init_objectives": the [ObjList]'s directives (+0x100; FUN_06f20230 inlined).
        std::map<unsigned int, MissionDirectiveList>::iterator objList =
            m_ObjLists.find(ship->m_InitObjectives.m_ID);
        if (objList != m_ObjLists.end())
            params->m_Directives = objList->second;

        // "init_metabehavior": the directives are dropped and the [MetaBehavior]'s first
        // object becomes the block's guide description. Retail reads the first node's value
        // without an empty test.
        std::map<unsigned int, MissionMetaBehaviorList>::iterator meta =
            m_MetaBehaviors.find(ship->m_InitMetaBehavior.m_ID);
        if (!(meta != m_MetaBehaviors.end()))
            continue;

        params->m_Directives.Clear();                                         // FUN_06ed2a00
        CGuideDescBase* desc = meta->second.items.front();
        if (params->m_GuideDesc == desc)
            continue;

        if (params->m_GuideDesc != nullptr)
        {
            params->m_GuideDesc->Release();
            params->m_GuideDesc = nullptr;
        }
        params->m_GuideDesc = desc;
        if (desc != nullptr)
            desc->AddRef();
    }

    // A named formation lays the blocks out around the placement (FUN_06f66c80; retail looks
    // the formation up twice); an unknown one stops the creation.
    if (!group->formation.IsEmpty())
    {
        if (FindFormation(&group->formation.m_ID) != nullptr)
            PlaceFormationBlocks(&blocks, FindFormation(&group->formation.m_ID), &placement);
        else
            noFormation = true;
    }

    // The dock target: the record's +0xdc, or the "arrival_obj" solar.
    unsigned int dockTarget = group->arrivalObjID;
    if (group->arrivalObj.length != 0)
        dockTarget = GetSolarID(&group->arrivalObj);

    // CreateNpcShips (TU58 FUN_06f73810) in the record's system, else in the player's.
    if (group->system != nullptr)
    {
        if (!noFormation)
            group->system->CreateNpcShips(&blocks, dockTarget, nullptr);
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
    info.orientation.e[0][0] = 1.0f;
    info.orientation.e[1][1] = 1.0f;
    info.orientation.e[2][2] = 1.0f;
    info.vibeGroupID = -1;
    info.visitValue = 1;
    info.hitPts = -1;

    // The record's id is its nickname id.
    CSystemInfo* playerSystem = m_PlayerState->GetSystemRecord();
    std::strcpy(info.nickname, solar->m_Nickname.data);
    solar->m_SpaceObjID = pub::GetNicknameID(info.nickname);
    info.controllerID = m_ControllerID;
    info.solarArchID = solar->m_ArchetypeID;
    info.systemID = playerSystem != nullptr ? playerSystem->m_SystemID : 0;

    // A solar with a positive radius whose record position is taken moves to an empty spot.
    // Retail quirk: the gender slot below shares its stack dword with System, and the
    // GetEmptyPos branch stores its PosSelectionType 3 there. PickGender (FUN_06f4f7c0)
    // overwrites it only when the faction has voices, so otherwise PickSpaceCostume compares
    // this leftover (a heap pointer or 3) with the costume genders (0/1/2) and never matches.
    int genderSlot = (int)reinterpret_cast<uintptr_t>(system);
    Vector position = solar->m_Position;
    if (playerSystem != nullptr && solar->m_Radius > 0.0f)
    {
        unsigned int const systemID = system->m_SystemID;
        bool empty = true;
        pub::SpaceObj::IsPosEmpty(systemID, solar->m_Position, solar->m_Radius, empty);
        if (!empty)
        {
            Transform base;
            base.rotation = solar->m_Orientation;
            base.translation = solar->m_Position;
            pub::SpaceObj::PosSelectionType const selection = pub::SpaceObj::POS_SEL_3D_VOLUME;
            genderSlot = (int)selection;
            pub::SpaceObj::GetEmptyPos(systemID, base, solar->m_Radius, solar->m_Radius, selection,
                                       position);
        }
    }

    info.position = position;
    info.loadoutID = solar->m_LoadoutID;
    info.vibeGroupID = (int)solar->m_VibeGroupID;
    info.orientation = solar->m_Orientation;
    info.dockingBaseID = solar->m_BaseID;
    info.visitValue = solar->m_Visit;
    info.costumeHead = solar->m_SpaceCostume.m_PartIDs[0];
    info.costumeBody = solar->m_SpaceCostume.m_PartIDs[1];
    info.costumeLeftHand = solar->m_SpaceCostume.m_PartIDs[2];
    info.costumeRightHand = solar->m_SpaceCostume.m_PartIDs[3];
    info.costumeAccessoryCount = (int)solar->m_SpaceCostume.m_AccessoryCount;
    for (int index = 0; index < info.costumeAccessoryCount; ++index)
        info.costumeAccessory[index] = solar->m_SpaceCostume.m_AccessoryIDs[index];
    info.voiceID = solar->m_VoiceID;

    {
        FmtStr empty;
        pub::Reputation::Alloc(info.vibeGroupID, solar->m_Name, empty);
    }
    pub::Reputation::SetAffiliation(info.vibeGroupID, solar->m_Faction);

    // No head or no voice: the faction's picks, starting from GenderSlot (see above).
    if ((solar->m_SpaceCostume.m_PartIDs[0] & ID_VALUE_MASK) == 0 || (solar->m_VoiceID & ID_VALUE_MASK) == 0)
    {
        CFactionProps* faction = GetFactionProps(&solar->m_Faction);
        if (faction != nullptr)
        {
            int gender = genderSlot;
            faction->PickGender(&gender);
            if ((solar->m_SpaceCostume.m_PartIDs[0] & ID_VALUE_MASK) == 0)
            {
                // Retail passes &Info+0x40, which is laid out as a Costume; the pick writes it
                // only on success, so the copy round trip leaves Info as it was otherwise.
                Costume infoCostume;
                infoCostume.m_PartIDs[0] = info.costumeHead;
                infoCostume.m_PartIDs[1] = info.costumeBody;
                infoCostume.m_PartIDs[2] = info.costumeLeftHand;
                infoCostume.m_PartIDs[3] = info.costumeRightHand;
                for (int index = 0; index < 8; ++index)
                    infoCostume.m_AccessoryIDs[index] = info.costumeAccessory[index];
                infoCostume.m_AccessoryCount = (unsigned int)info.costumeAccessoryCount;
                faction->PickSpaceCostume(gender, &infoCostume);
                info.costumeHead = infoCostume.m_PartIDs[0];
                info.costumeBody = infoCostume.m_PartIDs[1];
                info.costumeLeftHand = infoCostume.m_PartIDs[2];
                info.costumeRightHand = infoCostume.m_PartIDs[3];
                info.costumeAccessoryCount = (int)infoCostume.m_AccessoryCount;
                for (int index = 0; index < 8; ++index)
                    info.costumeAccessory[index] = infoCostume.m_AccessoryIDs[index];
            }
            if ((solar->m_VoiceID & ID_VALUE_MASK) == 0)
                faction->PickVoice((unsigned int)gender, &info.voiceID);
        }
    }

    if (pub::SpaceObj::CreateSolar(solar->m_SpaceObjID, info) != 0)
        return false;

    pub::AI::CSetPersonalityParams op;
    op.m_StateGraphID = pub::StateGraph::GetStateGraph("NOTHING", pub::StateGraph::LEADER);
    op.m_DirectiveCallbackObject = nullptr;
    op.m_ContentCallbackObject = nullptr;
    if (solar->m_Pilot != 0)
    {
        op.m_SetPersonality = 1;
        op.m_Value = solar->m_Personality;
    }
    pub::AI::SubmitState(solar->m_SpaceObjID, &op);
    solar->m_Spawned = 1;

    std::list<unsigned int>::iterator label = solar->m_LabelIDs.begin();
    for (; label != solar->m_LabelIDs.end(); ++label)
        m_LabelObjects.insert(std::make_pair(*label, solar->m_SpaceObjID));

    // [Invulnerables] rows of this nickname (strcmp).
    std::list<MissionInvulnerable>::iterator invIt = m_Invulnerables.begin();
    for (; invIt != m_Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(solar->m_Nickname.data, invIt->nickname.data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(solar->m_SpaceObjID, true, invIt->playerCanDamage != 0, invIt->maxHPLoss);
    }

    // [Decloaked] rows of this nickname.
    std::list<FixedString<0x30>>::iterator decIt = m_DecloakedNames.begin();
    for (; decIt != m_DecloakedNames.end(); ++decIt)
    {
        if (std::strcmp(solar->m_Nickname.data, decIt->data) != 0)
            continue;
        pub::SpaceObj::EQInfo equipInfo;
        std::memset(&equipInfo, 0, sizeof(equipInfo));
        equipInfo.type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        equipInfo.equipID = 0;
        pub::SpaceObj::ActivateEquipment(solar->m_SpaceObjID, &equipInfo);
    }

    // A [MarkObj] name equal to the nickname.
    std::list<FixedString<0x30>>::iterator markIt = m_MarkObjNames.begin();
    for (; markIt != m_MarkObjNames.end(); ++markIt)
    {
        if (std::strcmp(markIt->data, solar->m_Nickname.data) == 0)
            break;
    }
    if (markIt != m_MarkObjNames.end())
        pub::Player::MarkObj(m_PlayerID, solar->m_SpaceObjID, 1);

    // AddMissionObject = FUN_06f743e0.
    playerSystem->AddMissionObject(solar->m_SpaceObjID);
    return true;
}

// FUN_06f16fa0.
void CMissionObject::SpawnMissionLoot(MissionLoot* loot)
{
    if (FindContentPlayerState(m_PlayerID) == nullptr)
        return;
    if (m_PlayerState->GetSystemRecord() == nullptr)
        return;

    loot->m_Info.systemID = m_PlayerState->GetSystemRecord()->m_SystemID;
    loot->m_Info.canAITractor = 0;
    loot->m_Info.mission = loot->m_CannotJettison;

    int result;
    if (loot->m_RelPos != 0)
    {
        // The anchor (GetLabelObjectID inlined); none: nothing is created.
        unsigned int anchor = 0;
        if (FindContentPlayerState(m_PlayerID) != nullptr && m_PlayerState->m_ShipObject != nullptr)
        {
            anchor = GetLabelShipID(&loot->m_RelPosObj);
            if ((anchor & ID_VALUE_MASK) == 0)
            {
                anchor = GetLootID(&loot->m_RelPosObj);
                if ((anchor & ID_VALUE_MASK) == 0)
                    anchor = GetSolarID(&loot->m_RelPosObj);
            }
        }
        if ((anchor & ID_VALUE_MASK) == 0)
            return;
        Vector anchorPosition;
        Matrix anchorOrientation;
        if (pub::SpaceObj::GetLocation(anchor, anchorPosition, anchorOrientation) != 0)
            return;
        loot->m_Info.position.x = anchorPosition.x + loot->m_RelPosOffset.x;
        loot->m_Info.position.y = anchorPosition.y + loot->m_RelPosOffset.y;
        loot->m_Info.position.z = anchorPosition.z + loot->m_RelPosOffset.z;
        result = pub::SpaceObj::CreateLoot(loot->m_SpaceObjID, loot->m_Info);
    }
    else
    {
        result = pub::SpaceObj::CreateLoot(loot->m_SpaceObjID, loot->m_Info);
    }
    if (result != 0)
        return;

    loot->m_Spawned = 1;
    std::list<unsigned int>::iterator label = loot->m_LabelIDs.begin();
    for (; label != loot->m_LabelIDs.end(); ++label)
        m_LabelObjects.insert(std::make_pair(*label, loot->m_SpaceObjID));

    std::list<MissionInvulnerable>::iterator invIt = m_Invulnerables.begin();
    for (; invIt != m_Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(loot->m_Nickname.data, invIt->nickname.data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(loot->m_SpaceObjID, true, invIt->playerCanDamage != 0, invIt->maxHPLoss);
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
        if (_stricmp(solar->m_Nickname.data, name->data) != 0)
            continue;
        // A given placement replaces the record's transform for the spawn only.
        Vector const savedPosition = solar->m_Position;
        Matrix const savedOrientation = solar->m_Orientation;
        if (placement != nullptr)
        {
            solar->m_Position = placement->translation;
            solar->m_Orientation = placement->rotation;
        }
        result = SpawnMissionSolarRecord(&*solar);
        solar->m_Position = savedPosition;
        solar->m_Orientation = savedOrientation;
    }
    return result;
}

// FUN_06f171a0 (TU58 FUN_06f746f0). The cached player state is not null-tested.
void CMissionObject::DestroyMissionObjects()
{
    std::list<MissionSolar>::iterator it = m_MissionSolars.begin();
    for (; it != m_MissionSolars.end(); ++it)
        it->m_Spawned = 0;
    CSystemInfo* system = m_PlayerState->GetSystemRecord();
    if (system != nullptr)
        system->DestroyMissionObjects();
}

// The prefix of FUN_06f14780.
void CMissionObject::RegisterNpc(CContentNpcShip* const* npcParms)
{
    CContentNpcShip* npc = *npcParms;
    unsigned int npcID = npc->m_SpaceObjID;
    m_NpcObjects.emplace(npcID, npc);

    std::list<MissionInvulnerable>::iterator invIt = m_Invulnerables.begin();
    for (; invIt != m_Invulnerables.end(); ++invIt)
    {
        if (std::strcmp(npc->m_Nickname.data, invIt->nickname.data) != 0)
            continue;
        pub::SpaceObj::SetInvincible(npcID, true, invIt->playerCanDamage != 0, invIt->maxHPLoss);
    }

    std::list<FixedString<0x30>>::iterator decIt = m_DecloakedNames.begin();
    for (; decIt != m_DecloakedNames.end(); ++decIt)
    {
        if (std::strcmp(npc->m_Nickname.data, decIt->data) != 0)
            continue;
        pub::SpaceObj::EQInfo equipInfo;
        std::memset(&equipInfo, 0, sizeof(equipInfo));
        equipInfo.type = pub::SpaceObj::EQINFO_TYPE_CLOAK;
        equipInfo.equipID = 0;
        pub::SpaceObj::ActivateEquipment(npcID, &equipInfo);
    }
}
