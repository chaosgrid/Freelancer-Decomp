// CMissionObject::LoadMission (slot 25) and the [Msn*] records it fills: the constructors and
// copies of MissionLoot, MissionSolar, MissionMetaBehaviorList, CMissionShip and MissionShipGroup,
// with the value readers of each section.
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

#include "Missions/MissionObject.h"

#include "Core/ContentInternal.h"    // ContentMathEngine (DAT_06fd070c), OpenContentDataINI
#include "Guides/Guides.h"             // CContentGuide (mission ship slot +0x68), LoadMetaBehavior
#include "Missions/MissionDialogs.h"     // TU28 g_MissionDialogs / MissionDialog ([Dialog])
#include "Missions/MissionObjList.h"     // LoadObjList (TU40 FUN_06f25260), CObjListDirective
#include "NPCs/PilotPersonalities.h" // GetPilotPersonality (FUN_06f3e020)
#include "Encounters/RandomEncounters.h"   // CreateRandEncParams / CreateRandEncPopulator (TU31)
#include "Universe/SystemInfo.h"         // FindSystemInfo (FUN_06f75f30)
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"        // SUBOBJ_ID_NONE
#include "Server/Pub.h"

#include <cmath>
#include <cstring>
#include <string.h>

// ---------------------------------------------------------------------------------------
// LoadMission (slot 25, FUN_06f172f0) and its records
// ---------------------------------------------------------------------------------------

// ContentMathEngine() (DAT_06fd070c) is defined in Core/Content.cpp (ContentInternal.h).

namespace
{
    // FmtStr::destroy, then its six dwords zeroed.
    void ResetMissionFmtStr(FmtStr& text)
    {
        text.Destroy();
        text.m_Head = nullptr;
        text.m_MadLibID = 0;
        for (int index = 0; index < FmtStr::KIND_COUNT; ++index)
            text.m_ValueIndex[index] = 0;
    }

    // The orientation keys of FUN_06f172f0 and FUN_06f18eb0: values read in the order 2, 1,
    // 0, 3 (W v0, X v1, Y v2, Z v3), scaled by 1 / FUN_06f18be0 (x87 sum W^2 + X^2 + Y^2 + Z^2)
    // with each product stored as float.
    void ReadMissionOrientation(INIReader* reader, Matrix* outMatrix)
    {
        float const y = reader->GetValueFloat(2);
        float const x = reader->GetValueFloat(1);
        float const w = reader->GetValueFloat(0);
        float const z = reader->GetValueFloat(3);
        double const length = std::sqrt((double)w * w + (double)x * x +
                                        (double)y * y + (double)z * z);
        double const inverse = 1.0 / length;
        Quaternion quat;
        quat.w = (float)(w * inverse);
        quat.x = (float)(x * inverse);
        quat.y = (float)(y * inverse);
        quat.z = (float)(z * inverse);
        ContentMathEngine()->QuaternionToMatrix(*outMatrix, quat);
    }

    // [MsnLoot] values, written into the list's new last record.
    void LoadMissionLootValues(INIReader* reader, MissionLoot* loot)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                loot->m_Nickname = reader->GetValueString(0);
                loot->m_LabelIDs.push_back(CreateID(loot->m_Nickname.data));
            }
            else if (reader->IsValue("archetype"))
            {
                FixedString<0x40> name;
                name = reader->GetValueString(0);
                pub::GetEquipmentID(loot->m_Info.equipArchID, name.data);
            }
            else if (reader->IsValue("string_id"))
            {
                loot->m_Info.nameID = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("position"))
            {
                loot->m_Info.position.x = reader->GetValueFloat(0);
                loot->m_Info.position.y = reader->GetValueFloat(1);
                loot->m_Info.position.z = reader->GetValueFloat(2);
            }
            else if (reader->IsValue("rel_pos_obj"))
            {
                loot->m_RelPosObj = reader->GetValueString(0);
                loot->m_RelPos = 1;
            }
            else if (reader->IsValue("rel_pos_offset"))
            {
                loot->m_RelPosOffset.x = reader->GetValueFloat(0);
                loot->m_RelPosOffset.y = reader->GetValueFloat(1);
                loot->m_RelPosOffset.z = reader->GetValueFloat(2);
            }
            else if (reader->IsValue("orientation"))
            {
                Matrix rotation;
                ReadMissionOrientation(reader, &rotation);
                loot->m_Info.orientation = rotation;
            }
            else if (reader->IsValue("velocity"))
            {
                loot->m_Info.velocity.x = reader->GetValueFloat(0);
                loot->m_Info.velocity.y = reader->GetValueFloat(1);
                loot->m_Info.velocity.z = reader->GetValueFloat(2);
            }
            else if (reader->IsValue("angular_velocity"))
            {
                loot->m_Info.angularVelocity.x = reader->GetValueFloat(0);
                loot->m_Info.angularVelocity.y = reader->GetValueFloat(1);
                loot->m_Info.angularVelocity.z = reader->GetValueFloat(2);
            }
            else if (reader->IsValue("equip_amount"))
            {
                loot->m_Info.units = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("health"))
            {
                loot->m_Info.hitPtsScale = reader->GetValueFloat(0);
            }
            else if (reader->IsValue("label"))
            {
                loot->m_LabelIDs.push_back(CreateID(reader->GetValueString(0)));
            }
            else if (reader->IsValue("can_jettison"))
            {
                loot->m_CannotJettison = reader->GetValueBool(0) ? 0 : 1;
            }
        }
    }

    // The [MsnSolar] orientation key inlines its own normalisation, which differs in x87
    // order: the sum runs W^2 + Z^2 + Y^2 + X^2 and 1 / length is stored as float before the
    // products.
    void ReadMissionSolarOrientation(INIReader* reader, Matrix* outMatrix)
    {
        float const y = reader->GetValueFloat(2);
        float const x = reader->GetValueFloat(1);
        float const w = reader->GetValueFloat(0);
        float const z = reader->GetValueFloat(3);
        double const sum = (double)w * w + (double)z * z +
                           (double)y * y + (double)x * x;
        float const inverse = (float)(1.0 / std::sqrt(sum));
        Quaternion quat;
        quat.w = (float)((double)w * inverse);
        quat.x = (float)((double)inverse * x);
        quat.y = (float)((double)inverse * y);
        quat.z = (float)((double)inverse * z);
        ContentMathEngine()->QuaternionToMatrix(*outMatrix, quat);
    }

    // [MsnSolar] values. The nickname, faction, archetype, loadout, base and label keys read the
    // value with the no-index get_value_string (IAT 06fb3054).
    void LoadMissionSolarValues(INIReader* reader, MissionSolar* solar)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                solar->m_Nickname = reader->GetValueString();
                solar->m_LabelIDs.push_back(CreateID(solar->m_Nickname.data));
            }
            else if (reader->IsValue("position"))
            {
                // Read in the order 1, 0, 2.
                float const y = reader->GetValueFloat(1);
                float const x = reader->GetValueFloat(0);
                float const z = reader->GetValueFloat(2);
                solar->m_Position = {x, y, z};
            }
            else if (reader->IsValue("orientation"))
            {
                ReadMissionSolarOrientation(reader, &solar->m_Orientation);
            }
            else if (reader->IsValue("faction"))
            {
                pub::Reputation::GetReputationGroup(solar->m_Faction, reader->GetValueString());
            }
            else if (reader->IsValue("string_id"))
            {
                solar->m_Name.BeginMadLib((unsigned int)reader->GetValueInt(0));
                solar->m_Name.EndMadLib();
            }
            else if (reader->IsValue("pilot"))
            {
                // Only when FUN_06f3e020 returns exactly 1.
                unsigned int pilotID = CreateID(reader->GetValueString(0));
                if (GetPilotPersonality(&pilotID, &solar->m_Personality))
                    solar->m_Pilot = 1;
            }
            else if (reader->IsValue("archetype"))
            {
                solar->m_ArchetypeID = pub::GetNicknameID(reader->GetValueString());
            }
            else if (reader->IsValue("loadout"))
            {
                pub::GetLoadoutID(solar->m_LoadoutID, reader->GetValueString());
            }
            else if (reader->IsValue("system"))
            {
                pub::GetSystemID(solar->m_SystemID, reader->GetValueString(0));
            }
            else if (reader->IsValue("base"))
            {
                pub::GetBaseID(solar->m_BaseID, reader->GetValueString());
            }
            else if (reader->IsValue("voice"))
            {
                pub::GetVoiceID(solar->m_VoiceID, reader->GetValueString(0));
            }
            else if (reader->IsValue("radius"))
            {
                solar->m_Radius = reader->GetValueFloat(0);
            }
            else if (reader->IsValue("label"))
            {
                solar->m_LabelIDs.push_back(CreateID(reader->GetValueString()));
            }
            else if (reader->IsValue("costume"))
            {
                ParseSpaceCostume(&solar->m_SpaceCostume, reader);
            }
            else if (reader->IsValue("visit"))
            {
                if (_stricmp(reader->GetValueString(0), "unknowable") == 0)
                    solar->m_Visit = 0x80;
            }
        }
    }

    // [Mission] values.
    void LoadMissionHeaderValues(INIReader* reader, CMissionObject* mission)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("mission_title"))
            {
                mission->m_MissionTitle.BeginMadLib((unsigned int)reader->GetValueInt(0));
                mission->m_MissionTitle.EndMadLib();
            }
            else if (reader->IsValue("mission_offer"))
            {
                mission->m_MissionOffer.BeginMadLib((unsigned int)reader->GetValueInt(0));
                mission->m_MissionOffer.EndMadLib();
            }
            else if (reader->IsValue("reward"))
            {
                mission->m_Reward = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("npc_ship_file"))
            {
                // OpenContentDataINI (FUN_06f24280) is not tested; LoadNpcShipArchs =
                // FUN_06f32510.
                INIReader npcShipReader;
                OpenContentDataINI(reader->GetValueString(0), &npcShipReader);
                LoadNpcShipArchs(&npcShipReader, &mission->m_NpcShipArchs);
                npcShipReader.Close();
            }
        }
    }

    // FUN_06f18eb0: the values of one [MsnShip]/[MsnFormation] section into Group, the new last
    // record of Groups (+0xb8). The template ship slot is appended first and Current is that
    // slot; "formation" and "ship" drop it (Current = null). The keys that write through Current
    // have no null test (retail neither).
    void LoadMissionShipValues(INIReader* reader, MissionShipGroup* group,
                               std::list<MissionShipGroup>* groups)
    {
        group->ships.push_back(CMissionShip());
        CMissionShip* current = &group->ships.back();
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                group->nickname = reader->GetValueString();
                current->m_Nickname = group->nickname.data;
                unsigned int const nicknameID = CreateID(reader->GetValueString());
                current->m_LabelIDs.push_back(nicknameID);
            }
            else if (reader->IsValue("npc"))
            {
                current->m_NpcID.m_ID = CreateID(reader->GetValueString());
            }
            else if (reader->IsValue("random_name"))
            {
                current->m_RandomName = reader->GetValueBool(0) ? 1 : 0;
            }
            else if (reader->IsValue("label"))
            {
                current->m_LabelIDs.push_back(CreateID(reader->GetValueString()));
            }
            else if (reader->IsValue("init_objectives"))
            {
                // Only while +0x64 is empty.
                if (current->m_InitMetaBehavior.IsEmpty())
                    current->m_InitObjectives.m_ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("init_metabehavior"))
            {
                // Only while +0x54 is empty.
                if (current->m_InitObjectives.IsEmpty())
                    current->m_InitMetaBehavior.m_ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("jumper"))
            {
                unsigned char const jumper = reader->GetValueBool(0) ? 1 : 0;
                current->m_Jumper = jumper;
                current->m_OriginalJumpFlag = jumper;
            }
            else if (reader->IsValue("cargo"))
            {
                // A failed GetGoodID skips the key; the count is read as a float.
                unsigned int goodID;
                if (pub::GetGoodID(goodID, reader->GetValueString(0)) == 0)
                {
                    MissionShipCargo entry;
                    entry.goodID = goodID;
                    entry.count = (int)reader->GetValueFloat(1);
                    current->m_Cargo.insert(current->m_Cargo.end(), 1, entry);
                }
            }
            else if (reader->IsValue("hit_points"))
            {
                int const hitPoints = reader->GetValueInt(0);
                current->m_HitPoints = hitPoints;
                current->m_OriginalHitPoints = hitPoints;
            }
            else if (reader->IsValue("radius"))
            {
                current->m_Radius = reader->GetValueFloat(0);
            }
            else if (reader->IsValue("system"))
            {
                // Only a found record is stored.
                unsigned int systemID;
                if (pub::GetSystemID(systemID, reader->GetValueString(0)) == 0)
                {
                    CSystemInfo* system = FindSystemInfo(&systemID);
                    if (system != nullptr)
                        group->system = system;
                }
            }
            else if (reader->IsValue("position"))
            {
                // Read in the order 1, 0, 2.
                float const y = reader->GetValueFloat(1);
                float const x = reader->GetValueFloat(0);
                float const z = reader->GetValueFloat(2);
                group->position = {x, y, z};
            }
            else if (reader->IsValue("rel_pos"))
            {
                // The heading is in degrees (DAT_06fb6060 = pi/180).
                group->relPos = 1;
                group->relPosHeading = reader->GetValueFloat(0) * 0.0174532925f;
                group->relPosObj = reader->GetValueString(1);
                if (!reader->IsValueEmpty(2))
                    group->relPosRange = reader->GetValueFloat(2);
            }
            else if (reader->IsValue("orientation"))
            {
                // The [MsnSolar] normalisation, not the [MsnLoot] one.
                group->orientationFlag = 1;
                Matrix rotation;
                ReadMissionSolarOrientation(reader, &rotation);
                group->orientation = rotation;
            }
            else if (reader->IsValue("arrival_obj"))
            {
                // Every slot's radius is zeroed.
                std::vector<CMissionShip>::iterator shipIt = group->ships.begin();
                for (; shipIt != group->ships.end(); ++shipIt)
                    shipIt->m_Radius = 0.0f;
                group->arrivalObj = reader->GetValueString(0);
                if (!reader->IsValueEmpty(1))
                    group->arrivalDockIndex = reader->GetValueInt(1);
            }
            else if (reader->IsValue("formation"))
            {
                if (current != nullptr)
                {
                    group->ships.pop_back();
                    current = nullptr;
                }
                group->formation.m_ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("ship"))
            {
                if (current != nullptr)
                {
                    group->ships.pop_back();
                    current = nullptr;
                }
                FixedString<0x30> shipName;
                shipName = reader->GetValueString(0);
                // The first record of Groups with that name (strcmp) gives a copy of its first
                // slot, then leaves the list.
                std::list<MissionShipGroup>::iterator it = groups->begin();
                for (; it != groups->end(); ++it)
                {
                    if (std::strcmp(shipName.data, it->nickname.data) == 0)
                        break;
                }
                if (it == groups->end())
                    continue;
                {
                    CMissionShip const copy(it->ships.front());
                    group->ships.insert(group->ships.end(), 1, copy);
                }
                groups->erase(it);
            }
        }
    }
}

// The stack template in FUN_06f172f0.
MissionLoot::MissionLoot()
    : m_SpaceObjID(0)
    , m_Spawned(0)
    , m_RelPos(0)
    , Field_0xe8(0)
    , m_SubObjID(SUBOBJ_ID_NONE)
    , m_CannotJettison(0)
{
    m_Nickname.length = 0;
    m_Nickname.data[0] = '\0';
    // FUN_06f18c10. Retail does not write LootInfo +0x62/+0x63.
    std::memset(&m_Info, 0, sizeof(m_Info));
    m_Info.orientation.e[0][0] = 1.0f;
    m_Info.orientation.e[1][1] = 1.0f;
    m_Info.orientation.e[2][2] = 1.0f;
    m_Info.canAITractor = 1;
    m_Info.mission = 0;
    m_RelPosObj.length = 0;
    m_RelPosObj.data[0] = '\0';
    m_RelPosOffset = {0.0f, 0.0f, 0.0f};
}

// The stack template in FUN_06f172f0.
MissionSolar::MissionSolar()
    : m_SpaceObjID(0)
    , m_Spawned(0)
    , m_Pilot(0)
    , m_Radius(150.0f)
    , m_ArchetypeID(0)
    , m_SystemID(0)
    , m_LoadoutID(0)
    , m_VibeGroupID(-1)
    , m_Faction(0xffffffff)
    , m_BaseID(0)
    , m_VoiceID(0)
    , m_CostumeID(0)
    , m_Visit(0)
{
    m_Nickname.length = 0;
    m_Nickname.data[0] = '\0';
    std::memset(&m_Orientation, 0, sizeof(m_Orientation));
    m_Orientation.e[0][0] = 1.0f;
    m_Orientation.e[1][1] = 1.0f;
    m_Orientation.e[2][2] = 1.0f;
    m_Position = {0.0f, 0.0f, 0.0f};
    // FUN_06eac5b0 leaves the accessories as they are.
    m_SpaceCostume.m_PartIDs[0] = 0;
    m_SpaceCostume.m_PartIDs[1] = 0;
    m_SpaceCostume.m_PartIDs[2] = 0;
    m_SpaceCostume.m_PartIDs[3] = 0;
    m_SpaceCostume.m_AccessoryCount = 0;
}

// MissionDirectiveList's bodies (FUN_06f20230 copy, FUN_06ed2a00 Clear) are in
// ObjListDirective.h.

// FUN_06f20230 (the same body as the directive list copy).
MissionMetaBehaviorList::MissionMetaBehaviorList(MissionMetaBehaviorList const& other)
    : items(other.items)
{
    std::list<CMetaBehavior*>::iterator it = items.begin();
    for (; it != items.end(); ++it)
        (*it)->AddRef();
}

// Inlined in FUN_06f172f0 and the +0x114 node value dtor (FUN_06f1e120).
MissionMetaBehaviorList::~MissionMetaBehaviorList()
{
    std::list<CMetaBehavior*>::iterator it = items.begin();
    for (; it != items.end(); ++it)
        (*it)->Release();
    items.clear();
}

// The template in FUN_06f18eb0.
CMissionShip::CMissionShip()
    : m_Jumper(0)
    , m_OriginalJumpFlag(0)
    , m_Priority(0)
    , m_RandomName(0)
    , m_HitPoints(-1)
    , m_OriginalHitPoints(-1)
    , m_Radius(7.0f)
{
    m_Nickname.length = 0;
    m_Nickname.data[0] = '\0';
    m_NpcID.Clear();
    m_InitObjectives.Clear();
    m_InitMetaBehavior.Clear();
}

// FUN_06ed2a60. The unwind states follow the member order.
CMissionShip::CMissionShip(CMissionShip const& other)
    : m_Nickname(other.m_Nickname)
    , m_NpcID(other.m_NpcID)
    , m_LabelIDs(other.m_LabelIDs)
    , m_Jumper(other.m_Jumper)
    , m_OriginalJumpFlag(other.m_OriginalJumpFlag)
    , m_Priority(other.m_Priority)
    , m_RandomName(other.m_RandomName)
    , m_InitObjectives(other.m_InitObjectives)
    , m_Directives(other.m_Directives)
    , m_InitMetaBehavior(other.m_InitMetaBehavior)
    , m_Guide(other.m_Guide)
    , m_Cargo(other.m_Cargo)
    , m_HitPoints(other.m_HitPoints)
    , m_OriginalHitPoints(other.m_OriginalHitPoints)
    , m_Radius(other.m_Radius)
{
}

// FUN_06ed34e0.
CMissionShip& CMissionShip::operator=(CMissionShip const& other)
{
    m_Nickname = other.m_Nickname.data;
    m_NpcID = other.m_NpcID;
    if (&m_LabelIDs != &other.m_LabelIDs)
        m_LabelIDs = other.m_LabelIDs;
    m_Jumper = other.m_Jumper;
    m_OriginalJumpFlag = other.m_OriginalJumpFlag;
    m_Priority = other.m_Priority;
    m_RandomName = other.m_RandomName;
    m_InitObjectives = other.m_InitObjectives;
    m_Directives = other.m_Directives;
    m_InitMetaBehavior = other.m_InitMetaBehavior;
    // No same-pointer test. The handle's raw stores do not touch the count.
    if (m_Guide.pointer != nullptr)
    {
        m_Guide.pointer->Release();
        m_Guide = nullptr;
    }
    m_Guide = other.m_Guide.pointer;
    if (m_Guide.pointer != nullptr)
        m_Guide.pointer->AddRef();
    m_Cargo = other.m_Cargo;
    m_HitPoints = other.m_HitPoints;
    m_OriginalHitPoints = other.m_OriginalHitPoints;
    m_Radius = other.m_Radius;
    return *this;
}

// FUN_06ed2c20: the body releases and clears the guide; the member handle is null by the time
// it is destroyed.
CMissionShip::~CMissionShip()
{
    if (m_Guide.pointer != nullptr)
    {
        m_Guide.pointer->Release();
        m_Guide = nullptr;
    }
}

// FUN_06f0e2d0. Retail writes the matrix and the position twice, with the same values.
MissionShipGroup::MissionShipGroup()
    : system(nullptr)
    , relPosHeading(0.0f)
    , relPosRange(2500.0f)
    , relPos(0)
    , orientationFlag(0)
    , arrivalObjID(0)
    , arrivalDockIndex(-1)
{
    nickname.length = 0;
    nickname.data[0] = '\0';
    std::memset(&orientation, 0, sizeof(orientation));
    orientation.e[0][0] = 1.0f;
    orientation.e[1][1] = 1.0f;
    orientation.e[2][2] = 1.0f;
    position = {0.0f, 0.0f, 0.0f};
    relPosObj.length = 0;
    relPosObj.data[0] = '\0';
    arrivalObj.length = 0;
    arrivalObj.data[0] = '\0';
    formation.Clear();
    formation.m_ID = CreateID("transport_liberty");
}

// FUN_06f172f0. Any other header is skipped.
void CMissionObject::LoadMission(INIReader* reader)
{
    reader->Reset();
    ResetMissionFmtStr(m_MissionTitle);
    ResetMissionFmtStr(m_MissionOffer);

    while (reader->ReadHeader())
    {
        if (reader->IsHeader("MsnLoot"))
        {
            // The keys write the new last record.
            m_MissionLoots.push_back(MissionLoot());
            LoadMissionLootValues(reader, &m_MissionLoots.back());
        }
        else if (reader->IsHeader("MsnSolar"))
        {
            m_MissionSolars.push_back(MissionSolar());
            LoadMissionSolarValues(reader, &m_MissionSolars.back());
        }
        else if (reader->IsHeader("MsnShip") || reader->IsHeader("MsnFormation"))
        {
            m_MissionShips.push_back(MissionShipGroup());
            LoadMissionShipValues(reader, &m_MissionShips.back(), &m_MissionShips);
        }
        else if (reader->IsHeader("MsnRandEnc"))
        {
            // A stack record, copied to the end of +0x98 when the section is done.
            MissionRandEnc record;
            while (reader->ReadValue())
            {
                if (reader->IsValue("nickname"))
                {
                    record.nickname = reader->GetValueString(0);
                    record.nicknameID.m_ID = CreateID(reader->GetValueString(0));
                }
                else if (reader->IsValue("encounter_type"))
                {
                    // "TL_Attack" / "SP_Attack" replace both objects and the populator reads the
                    // rest of the section into the parameters (slot 4 +0x10). Any other type
                    // keeps the objects.
                    char const* type = reader->GetValueString(0);
                    char const* paramsName = nullptr;
                    char const* populatorName = nullptr;
                    if (_stricmp(type, "TL_Attack") == 0)
                    {
                        paramsName = "TLParams";
                        populatorName = "TLPzr";
                    }
                    else if (_stricmp(type, "SP_Attack") == 0)
                    {
                        paramsName = "SPParams";
                        populatorName = "SPPzr";
                    }
                    if (paramsName != nullptr)
                    {
                        if (record.params != nullptr)
                        {
                            record.params->Release();
                            record.params = nullptr;
                        }
                        CreateRandEncParams(paramsName, &record.params.pointer);   // FUN_06efb830
                        if (record.populator != nullptr)
                        {
                            record.populator->Release();
                            record.populator = nullptr;
                        }
                        CreateRandEncPopulator(populatorName, &record.populator.pointer);  // FUN_06efb980
                        record.populator->Parse(reader, record.params);
                    }
                    // Retail does this for every type and does not test the object.
                    record.params->m_Labels.push_back(record.nicknameID.m_ID);
                    record.params->m_Labels.push_back(ID_MISSION_RANDOM_ENCOUNTER);
                    record.params->m_ControllerID = m_ControllerID;
                    record.params->m_Player = m_PlayerState;
                }
            }
            m_RandEncs.push_back(record);
        }
        else if (reader->IsHeader("ObjList"))
        {
            // A duplicate id keeps the first list.
            MissionDirectiveList directives;
            IDString nickname;
            nickname.Clear();
            LoadObjList(reader, &directives.m_Items, &nickname.m_ID);
            m_ObjLists.insert(std::map<unsigned int, MissionDirectiveList>::value_type(nickname.m_ID,
                                                                                    directives));
        }
        else if (reader->IsHeader("MetaBehavior"))
        {
            // LoadMetaBehavior = FUN_06f065e0. A duplicate id keeps the first list.
            MissionMetaBehaviorList objects;
            IDString nickname;
            nickname.Clear();
            LoadMetaBehavior(reader, &objects.items, &nickname.m_ID);
            m_MetaBehaviors.insert(
                std::map<unsigned int, MissionMetaBehaviorList>::value_type(nickname.m_ID, objects));
        }
        else if (reader->IsHeader("Dialog"))
        {
            // The first value is read without a test and must be "nickname", else the section
            // is skipped. A duplicate id keeps the first dialog.
            reader->ReadValue();
            if (reader->IsValue("nickname"))
            {
                unsigned int dialogID = CreateID(reader->GetValueString(0));
                MissionDialog dialog;
                dialog.m_ControllerID = m_ControllerID;
                dialog.m_System = nullptr;
                dialog.Load(reader);
                g_MissionDialogs.insert(
                    std::map<unsigned int, MissionDialog>::value_type(dialogID, dialog));
            }
        }
        else if (reader->IsHeader("Mission"))
        {
            LoadMissionHeaderValues(reader, this);
        }
        else if (reader->IsHeader("NNObjective"))
        {
            // The first player record is not null-tested.
            LoadNNObjective(reader, this, &GetFirstPlayer()->m_Objectives);
        }
    }
}
