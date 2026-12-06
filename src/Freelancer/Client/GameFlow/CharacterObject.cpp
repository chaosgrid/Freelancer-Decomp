// CharacterObject: a person in a base as a room object (deformable body, accessories,
// hotspot, idle and behaviour scripts), and the character hotspot. The classes are declared
// in CharacterObject.h.
//
// Retail: freelancer.exe, Client\gf\ObjectDeformable.cpp.

#include "CharacterObject.h"

#include "Interface/Controls/CargoBarControl.h" // ToolTipHoverInit / ToolTipHoverSetCaption
#include "Common/CliArch.h"     // PushMaterialPathPair, ResolveMaterialEntry, ReleaseMaterialEntrySlot
#include "Core/GameOptions.h"      // GetGameOption (FUN_005792b0)
#include "GameFlow/Thorn/Script.h"  // g_GFScriptManager (DAT_0066d2d0), GFScriptSequence
#include "Core/FrameTimer.h"        // GetClientFrameTimeCapped (FUN_0042d680)
#include "Core/Player.h" // GetPlayerVisitFlagsRetail / SetPlayerVisitFlagsRetail
#include "Common/Mouse.h"     // MouseSetCursor (FUN_0041dde0)
#include "LocationController.h" // GetClientLocationRoomScriptBehaviors (FUN_0043ad50)
#include "MirrorPropertyBucket.h"
#include "Common/MiscUtil.h"         // MiscUtilLoadEngineInstance, MiscUtilLoadIDsCopy, MiscUtilSphereInView
#include "NavBar.h"           // NavBarCharacterClicked (FUN_00442810), NavBarOpenButton (FUN_00442200)
#include "RoomControlHotspot.h"
#include "Interface/Controls/NNToolTipControl.h"        // NNToolTipHideGlobal (FUN_004be390)
#include "Space/PlayerSpawn.h"      // GetPlayerConnectionID (DAT_00673344)
#include "Network/ServerConnect.h"    // GetLocalServerInterface (DAT_0067ecd0)
#include "Space/Cameras/SpaceCamera.h"      // CSpaceCamera (DAT_0067dbf8)
#include "Interface/Controls/ToolTipHoverInfo.h"     // ToolTipHoverInfo / NNToolTipFeedHover (FUN_004be370)
#include "Core/Widescreen.h"      // port-only (Hor+)
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"   // Win3DTransformByMatrix (FUN_00423b90)

#include "DALib/DALib.h"
#include "Deformable2/IDeformable.h"
#include "Common/Object.h"
#include "Common/Hierarchy.h" // CompoundInstanceFindFirstName
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"       // ScriptBehavior
#include "Common/INIReader.h"        // StringAlloc, RefreshLoadingProgress
#include "Common/CmnMisc.h"       // malloc_strcpy / malloc_strfree / malloc_wstrcpy / get_projected_bounding_sphere
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"    // RtcSlider
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Server/IServer.h" // IServer
#include "Common/Universe.h"   // Universe::get_base (FUN_00445720)
#include "DACOM/DACOM.h"             // FDUMP, DACOM_CRC
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>

// Helpers local to this file.
namespace
{
    char const g_ObjectDeformableCpp[] = "E:\\FL\\Scratch\\Source\\Client\\gf\\ObjectDeformable.cpp";

    // DAT_00668848 (0x100 bytes, bss) -- FUN_00445720's result buffer; every exit
    // returns its address. That function is its only reader and writer.
    char g_BgcsContextBuffer[256];

    // DAT_00668948 (0x124 bytes) -- the body every "pc" character shares. The static
    // initializer LAB_00443e40 zeroes the instance and both four-entry arrays and registers an
    // empty atexit; zero initialization here is that.
    CharacterLODSet g_SharedCharacterLOD;

    // The dealer screen a role opens (inlined in FUN_00445c10 and LAB_00445d30): 2 -> 5,
    // 3 -> 7, 4 -> 8 (NavBarOpenButton, FUN_00442200); the bartender (1) and no role open
    // nothing.
    void OpenRoleDealer(int role)
    {
        if (role == CHARACTER_ROLE_BARTENDER)
            return;
        if (role == CHARACTER_ROLE_TRADER)
            NavBarOpenButton(HOTSPOT_START_DEALER);
        else if (role == CHARACTER_ROLE_SHIP_DEALER)
            NavBarOpenButton(HOTSPOT_START_SHIP_DEALER);
        else if (role == CHARACTER_ROLE_EQUIPMENT_DEALER)
            NavBarOpenButton(HOTSPOT_START_EQUIP_DEALER);
    }

    // LAB_00445d30 (cdecl) -- the stop callback of a click's behaviour script: A is the
    // character (the sequence's +0x1c).
    void __cdecl OnBehaviorScriptStopped(void* a, void* /*B*/, unsigned char /*bArg*/)
    {
        OpenRoleDealer(static_cast<CCharacterObject*>(a)->GetRole());
    }

    // FUN_00437020 (thiscall on the bucket) -- the first node whose behaviour has Key,
    // or null.
    MetaNode<ScriptBehavior>* FindBehaviorNode(MirrorPropertyBucket<ScriptBehavior>* bucket,
                                                unsigned key)
    {
        MetaNode<ScriptBehavior>* cursor = nullptr;
        while (bucket->m_List.Traverse(cursor, true))
        {
            if ((unsigned)cursor->data->GetBehaviorID() == key)
                return cursor;
        }
        return nullptr;
    }
} // namespace

// FUN_00443b60 (thiscall) -- build the deformable from the four bodyparts (0 body, 1 head,
// 2 left hand, 3 right hand) and read back its LOD switch table.
void CharacterLODSet::BuildDeformable(Bodypart const* const* bodyParts)
{
    // "low_character_lod" sets Flags bit 1 (Deformable2 skips LOD 0)
    // and raises the LOD limit of the non-first parts from 2 to 3.
    unsigned long partFlags = 0;
    unsigned long childLODLimit = 2;
    if (RtcSlider::IsEnabled("low_character_lod"))
    {
        partFlags = 2;
        childLODLimit = 3;
    }

    DeformPartDesc entries[4];
    int index = 0;
    for (index = 0; index < 4; ++index)
    {
        entries[index].lodCount = 0;
        entries[index].lods = nullptr;
        entries[index].field08 = 0;
        entries[index].path = nullptr;
        entries[index].flags = 0;
        entries[index].lodLimit = 0xFFFFFFFF;
    }

    // One entry per bodypart with a mesh; with FileSystem and Name zeroed Deformable2 opens
    // the part by Path.
    DeformLODDesc lodSlots[4][16];
    char paths[4][0x400];
    int count = 0;
    for (index = 0; index < 4; ++index)
    {
        Bodypart const* const part = bodyParts[index];
        if (part == nullptr || part->m_Mesh.empty())
            continue;
        strcpy(paths[count], GetFullFilename(part->m_Mesh.c_str()));
        int lod = 0;
        for (lod = 0; lod < 16; ++lod)
        {
            lodSlots[count][lod].fileSystem = nullptr;
            lodSlots[count][lod].name = nullptr;
        }
        entries[count].lodCount = 16;
        entries[count].lods = lodSlots[count];
        entries[count].field08 = 0;
        entries[count].path = paths[count];
        entries[count].flags = partFlags;
        entries[count].lodLimit = (index == 0) ? 0xFFFFFFFF : childLODLimit;
        ++count;
    }

    DeformPartTable table;
    table.count = count;
    table.entries = entries;
    RefreshLoadingProgress();

    // A material-library reference per bodypart mesh (FUN_0041aa50) while the body loads.
    Archetype::CliMaterialEntry* materials[4];
    for (index = 0; index < 4; ++index)
    {
        Bodypart const* const part = bodyParts[index];
        if (part == nullptr || part->m_Mesh.empty())
            continue;
        materials[index] = Archetype::ResolveMaterialEntry(part->m_Mesh.c_str(), true,
                                                           0xffffffff);
    }
    RefreshLoadingProgress();

    DALib::g_Deform->Create(&m_Instance, &table, nullptr, nullptr, nullptr);
    RefreshLoadingProgress();

    for (index = 0; index < 4; ++index)
    {
        Bodypart const* const part = bodyParts[index];
        if (part == nullptr || part->m_Mesh.empty())
            continue;
        Archetype::ReleaseMaterialEntrySlot(&materials[index]);
    }
    RefreshLoadingProgress();

    // Per bodypart, the LOD count the part came back with and each
    // LOD's switch distance (DetailSwitchTable::get_switch_distance(fraction * 100.0)); the
    // last one is the table's distance at 0. A part without a mesh gets 0 and no table.
    int entryIndex = 0;
    for (index = 0; index < 4; ++index)
    {
        Bodypart const* const part = bodyParts[index];
        if (part == nullptr || part->m_Mesh.empty())
        {
            m_Counts[index] = 0;
            m_Tables[index] = nullptr;
            continue;
        }
        int const lodCount = entries[entryIndex].lodCount;
        m_Counts[index] = lodCount;
        int lod = 0;
        for (lod = 0; lod < lodCount; ++lod)
        {
            DetailSwitchTable* const detailSwitchTable = part->m_Switch;
            float const fraction = (float)(
                (double)entries[entryIndex].lods[lod].fraction * 100.0);
            m_SwitchObject[index][lod] = detailSwitchTable->GetSwitchDistance(fraction);
            m_Tables[index] = detailSwitchTable;
        }
        if (m_Counts[index] > 0)
            m_SwitchObject[index][m_Counts[index] - 1] = part->m_Switch->GetSwitchDistance(0.0f);
        ++entryIndex;
    }
}

// ============================================================================================
// CharacterDesc
// ============================================================================================

CharacterDesc::CharacterDesc()
    : placement(nullptr)
    , placementIndex(-1)
    , scriptSpatial(0)
{
    // FUN_00443a90.
    pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(orient);
}

CharacterDesc::~CharacterDesc()
{
    // FUN_00443b10.
    props.Destroy();
}

// ============================================================================================
// CCharacterHotspot
// ============================================================================================

CCharacterHotspot::CCharacterHotspot()
    : m_Character(nullptr)
    , m_Offscreen(0)
{
}

CCharacterHotspot::~CCharacterHotspot()
{
    // FUN_00444960 (then ~CHotspot, FUN_00555ea0).
}

void CCharacterHotspot::UpdateScreenRect(ICamera* camera)
{
    // FUN_00555f60.
    const Vector* const where = DALib::g_Engine->GetInstancePosition(m_Character->GetEngineInstance());
    Vector center;
    center = *where;

    float screenX = 0.0f;
    float screenY = 0.0f;
    float radius = 0.0f;
    float depth = 0.0f;
    if (GetProjectedBoundingSphere(camera, center, 1.0f, screenX, screenY, radius, depth) == 0)
    {
        m_Offscreen = 1;
        m_ScreenRect.m_Left = 0;
        m_ScreenRect.m_Top = 0;
        m_ScreenRect.m_Width = 0;
        m_ScreenRect.m_Height = 0;
        return;
    }

    // The float constants 0.6f (0x005e1220) and 1.2f (0x005c9800) are widened to double.
    m_Offscreen = 0;
    int const left = (int)floor((double)screenX -
                                            (double)radius *
                                                (double)0.6f +
                                            0.5);
    int const top = (int)(
        floor((double)screenY - (double)radius + 0.5));
    int const width = (int)(
        floor((double)radius * (double)1.2f + 0.5));
    int const height = (int)(
        floor((double)radius + (double)radius + 0.5));
    m_ScreenRect.m_Left = left;
    m_ScreenRect.m_Top = top;
    m_ScreenRect.m_Width = width;
    m_ScreenRect.m_Height = height;
}

// ============================================================================================
// CCharacterObject
// ============================================================================================

CCharacterObject::PartCacheEntry::PartCacheEntry()
    : name(nullptr)
    , part(-1)
    , used(0)
{
    // LAB_00444060.
}

CCharacterObject::PartCacheEntry::~PartCacheEntry()
{
    // FUN_00444080: +0x04 = -1, the name freed (not cleared), +0x08 = 0.
    part = -1;
    if (name != nullptr)
        free(name);
    used = 0;
}

CCharacterObject::CCharacterObject(CRoomRuntime* inOwner, CharacterDesc const& desc)
    : CRoomObject(inOwner)
{
    // FUN_00443ed0.
    m_LOD.m_Instance = nullptr;
    int index = 0;
    for (index = 0; index < 4; ++index)
    {
        m_LOD.m_Counts[index] = 0;
        m_LOD.m_Tables[index] = nullptr;
    }
    m_Hotspot = nullptr;
    m_Role = CHARACTER_ROLE_NONE;
    m_Placement = nullptr;
    for (index = 0; index < 4; ++index)
        m_LODIDs[index] = -1;
    for (index = 0; index < MAX_ACCESSORIES; ++index)
    {
        m_AccessoryInstances[index] = -1;
        m_AccessoryHardpoints[index].Clear();
    }
    m_AccessoryCount = 0;
    m_Hovered = 0;
    m_DisplayName = nullptr;
    m_Hardpoints.Clear();
    m_OwnScript = nullptr;
    m_OwnScriptName = nullptr;
    m_OwnScriptPlaying = 0;
    m_ScriptState = CHARACTER_SCRIPT_OWN;
    m_ActiveMotions = 0;
    m_ActiveAims = 0;
    m_PoseDirty = 0;
    m_HasLastPose = 0;
    Load(desc);
}

CCharacterObject::~CCharacterObject()
{
    // FUN_004440c0.
    if (m_ScriptState == CHARACTER_SCRIPT_TAKEN_OVER)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_ObjectDeformableCpp, 0x175,
              "Character is being destroyed while still scripted, GAME IS ABOUT TO CRASH!!!\n");
    }
    // The own script is forgotten, not destroyed.
    if (m_OwnScript != nullptr)
    {
        m_OwnScript = nullptr;
        m_OwnScriptPlaying = 0;
        MallocStrfree(&m_OwnScriptName);
    }
    int index = 0;
    for (index = 0; index < m_AccessoryCount; ++index)
    {
        if (m_AccessoryInstances[index] != -1)
        {
            DALib::g_Engine->DestroyInstance(m_AccessoryInstances[index]);
            m_AccessoryInstances[index] = -1;
        }
        m_AccessoryHardpoints[index].Destroy();
    }
    m_AccessoryCount = 0;
    MallocWstrfree(&m_DisplayName);
    m_Hardpoints.Destroy();
    m_Props.Destroy();
    // An own body is destroyed; the shared one is left alone.
    if (m_SharedDeform == 0)
    {
        if (m_LOD.m_Instance != nullptr)
            DALib::g_Deform->Destroy(m_LOD.m_Instance);
        m_LOD.m_Instance = nullptr;
        for (index = 0; index < 4; ++index)
        {
            m_LOD.m_Counts[index] = 0;
            m_LOD.m_Tables[index] = nullptr;
        }
    }
    if (m_Hotspot != nullptr)
    {
        delete m_Hotspot;
        m_Hotspot = nullptr;
    }
    // The members' destructors and ~CRoomObject (FUN_005594b0) follow.
}

void CCharacterObject::Load(CharacterDesc const& desc)
{
    // FUN_00444290. A "pc" record (+0x1c == 1) shares the one body.
    RefreshLoadingProgress();
    m_Props = desc.props;
    m_Placement = desc.placement;
    m_PlacementIndex = desc.placementIndex;
    m_SharedDeform = (m_Props.GetCharType() == SETPOINT_CHAR_PC) ? 1 : 0;
    m_Role = CHARACTER_ROLE_NONE;

    // The role from the placement's setpoint segment.
    if (m_Placement != nullptr)
    {
        SetpointProperties setpoint;
        setpoint.ExtractFromName(m_Placement->m_Name);
        if (_stricmp(setpoint.GetSegment(), "bartender") == 0) // DACOM stricmp
            m_Role = CHARACTER_ROLE_BARTENDER;
        else if (_stricmp(setpoint.GetSegment(), "trader") == 0)
            m_Role = CHARACTER_ROLE_TRADER;
        else if (_stricmp(setpoint.GetSegment(), "shipdealer") == 0)
            m_Role = CHARACTER_ROLE_SHIP_DEALER;
        else if (_stricmp(setpoint.GetSegment(), "equipment") == 0)
            m_Role = CHARACTER_ROLE_EQUIPMENT_DEALER;
    }

    // The head is costume part 0, the body part 1.
    CostumeDescriptions const* const descs = GetCostumeDescriptions();
    Bodypart const* bodyParts[4];
    bodyParts[1] = descs->FindBodypart(1, m_Props.GetCost().m_PartIDs[0]);
    bodyParts[0] = descs->FindBodypart(0, m_Props.GetCost().m_PartIDs[1]);
    bodyParts[2] = descs->FindBodypart(2, m_Props.GetCost().m_PartIDs[2]);
    bodyParts[3] = descs->FindBodypart(3, m_Props.GetCost().m_PartIDs[3]);
    Accessory const* accessories[MAX_ACCESSORIES];
    int index = 0;
    for (index = 0; index < (int)m_Props.GetCost().m_AccessoryCount; ++index)
        accessories[index] = descs->FindAccessory(m_Props.GetCost().m_AccessoryIDs[index]);

    // The body -- built for this character, or the shared one (built the first time) copied in.
    if (m_SharedDeform == 0)
    {
        m_LOD.BuildDeformable(bodyParts);
    }
    else
    {
        if (g_SharedCharacterLOD.m_Instance == nullptr)
            g_SharedCharacterLOD.BuildDeformable(bodyParts);
        m_LOD.m_Instance = g_SharedCharacterLOD.m_Instance;
        for (index = 0; index < 4; ++index)
        {
            m_LOD.m_Counts[index] = g_SharedCharacterLOD.m_Counts[index];
            m_LOD.m_Tables[index] = g_SharedCharacterLOD.m_Tables[index];
            int lod16 = 0;
            for (lod16 = 0; lod16 < 16; ++lod16)
                m_LOD.m_SwitchObject[index][lod16] = g_SharedCharacterLOD.m_SwitchObject[index][lod16];
        }
    }

    // With a root bone, the pose and the height (RoomObject slot 3 with the position's y).
    int bone = -1;
    DALib::g_Deform->GetFirstBone(m_LOD.m_Instance, &bone);
    if (bone != -1)
    {
        DALib::g_Deform->SetPosePos(m_LOD.m_Instance, &desc.pos);
        SetFloorHeight(desc.pos.y);
        DALib::g_Deform->SetPoseOri(m_LOD.m_Instance, &desc.orient);
    }
    m_Hardpoints.AnalyzeInstance(bone);
    RefreshLoadingProgress();

    // Each accessory with a mesh: loaded (FUN_0041c540, the material entries into RoomObject
    // +0x20) and its m_AccessoryHardpoint connected to the body's m_CharacterHardpoint (IHardpoint
    // slot 6) when both exist.
    for (index = 0; index < (int)m_Props.GetCost().m_AccessoryCount; ++index)
    {
        Accessory const* const found = accessories[index];
        if (found == nullptr || found->m_Mesh.empty())
            continue;

        Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> paths;
        paths.cookie = 0;
        paths.begin = nullptr;
        paths.end = nullptr;
        paths.capacity = nullptr;
        std::list<std::string>::const_iterator it = found->m_Materials.begin();
        for (; it != found->m_Materials.end(); ++it)
        {
            CacheString name;
            name.Clear();
            name.m_Value = StringAlloc(it->c_str(), true);
            Archetype::PushMaterialPathPair(&paths, name.m_Value, 0xffffffff);
        }

        const InstanceIndex instance = MiscUtilLoadEngineInstance(found->m_Mesh.c_str(), DALib::g_Data,
                                                          nullptr, nullptr, &paths,
                                                          &m_MaterialEntries, nullptr);
        m_AccessoryInstances[index] = reinterpret_cast<long>(instance);
        m_AccessoryHardpoints[index].AnalyzeInstance(m_AccessoryInstances[index]);
        if (m_AccessoryInstances[index] != -1)
        {
            char const* const characterHP = found->m_CharacterHardpoint.c_str();
            char const* const accessoryHP = found->m_AccessoryHardpoint.c_str();
            int const characterIndex = m_Hardpoints.FindName(characterHP);
            int const accessoryIndex = m_AccessoryHardpoints[index].FindName(accessoryHP);
            if (characterIndex != -1 && accessoryIndex != -1)
            {
                NameKey accessoryKey;
                accessoryKey.name = accessoryHP;
                accessoryKey.crc = DACOM_CRC::GetCRC32(accessoryHP);
                NameKey characterKey;
                characterKey.name = characterHP;
                characterKey.crc = DACOM_CRC::GetCRC32(characterHP);
                const InstanceIndex accessoryPart = m_AccessoryHardpoints[index].GetInstance(accessoryIndex);
                const InstanceIndex characterPart =
                    m_Hardpoints.GetInstance(characterIndex);
                DALib::g_Hardpoint->ConnectHardpoints(characterPart, &characterKey, accessoryPart,
                                                    &accessoryKey);
            }
        }
        delete[] paths.begin;
    }

    m_AccessoryCount = (int)m_Props.GetCost().m_AccessoryCount;
    RefreshLoadingProgress();

    // The hotspot is enabled only with a behaviour or a role (FUN_00445a60, inlined).
    m_Hotspot = new CCharacterHotspot();
    m_Hotspot->SetCharacter(this);
    m_Hotspot->m_Enabled = 1;
    m_Hotspot->m_Owner = this;
    m_Hotspot->m_Cookie = 0;
    UpdateHotspotEnabled();

    // The record's ids (FUN_0041c770), else its wide name.
    m_DisplayName = nullptr;
    if (m_Props.GetNameIDs() != 0)
        MiscUtilLoadIDsCopy(&m_DisplayName, m_Props.GetNameIDs());
    else
        MallocWstrcpy(&m_DisplayName, m_Props.GetNameWide());

    // No self-update until the room starts it; the idle script (+0x1ac) becomes the own script
    // unless it already is.
    SetNoUpdate(1);
    unsigned char const spatial = desc.scriptSpatial;
    char const* const idleScript = m_Props.GetScript();
    bool same = false;
    if (idleScript != nullptr && m_OwnScriptName != nullptr &&
        _stricmp(idleScript, m_OwnScriptName) == 0) // DACOM stricmp
    {
        same = true;
    }
    if (!same)
    {
        if (m_OwnScript != nullptr)
        {
            g_GFScriptManager.DestroySequence(m_OwnScript);
            m_OwnScript = nullptr;
            m_OwnScriptPlaying = 0;
            MallocStrfree(&m_OwnScriptName);
        }
        MallocStrcpy(&m_OwnScriptName, idleScript);
        m_OwnScript = CreateOwnScript(idleScript, spatial);
        if (m_ScriptState == CHARACTER_SCRIPT_OWN && m_OwnScript != nullptr)
        {
            m_OwnScript->Play();
            m_OwnScriptPlaying = 1;
        }
    }

    // One full step, then a random fraction (rand() / 32768, DAT_005caeec) when it is above 0.
    if (m_OwnScript != nullptr)
        m_OwnScript->AdvanceCurrent(1.0f);
    float const random = (float)rand() * 3.0517578125e-05f;
    if (m_OwnScript != nullptr && random > 0.0f)
        m_OwnScript->AdvanceCurrent(random);

    SetRenderMode(ROOM_RENDER_MESH);
    SetLightGroup(0);
    SetLayer(0);
}

InstanceIndex CCharacterObject::GetEngineInstance()
{
    // LAB_00444970: IDeformable slot 18 into an int that starts at -1.
    int bone = -1;
    DALib::g_Deform->GetFirstBone(m_LOD.m_Instance, &bone);
    return (intptr_t)bone;
}

void CCharacterObject::SetFloorHeight(float value)
{
    // LAB_004449a0: IDeformable slot 24 with the value, +0x1c = value, +0x378 = 1.
    DALib::g_Deform->SetHeight(m_LOD.m_Instance, value);
    m_FloorHeight = value;
    m_PoseDirty = 1;
}

void CCharacterObject::Update(double deltaSeconds)
{
    // LAB_004449d0.
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_CHARACTERS) == 0)
        return;

    // A script let go of the character -- its own script again, and
    // no self-update.
    if (m_ScriptState == CHARACTER_SCRIPT_RELEASED)
    {
        m_ScriptState = CHARACTER_SCRIPT_OWN;
        RestartOwnScript();
        SetNoUpdate(1);
    }

    // A pose other than last frame's (compared bitwise, dword by dword) marks the pose dirty.
    Vector pos;
    pos = *DALib::g_Engine->GetInstancePosition(GetEngineInstance());
    Matrix orient;
    orient = *DALib::g_Engine->GetInstanceOrientation(GetEngineInstance());
    if (m_HasLastPose == 0 || memcmp(&m_LastPos, &pos, sizeof(pos)) != 0 ||
        memcmp(&m_LastOrient, &orient, sizeof(orient)) != 0)
    {
        m_PoseDirty = 1;
    }
    m_LastPos = pos;
    m_LastOrient = orient;
    m_HasLastPose = 1;

    // IAnimation2 slot 27 and IEngine slot 27.
    if (m_ActiveMotions != 0 || m_ActiveAims != 0 || m_PoseDirty != 0)
    {
        float const time = (float)deltaSeconds;
        DALib::g_Anim->MixerWalk((unsigned long)(
                                   (uintptr_t)GetEngineInstance()),
                               time);
        DALib::g_Engine->UpdateInstance(GetEngineInstance(), 0, AsOpaqueDword(time));
    }

    // Over a 3D window: the arrow cursor, and no name.
    if (Win3DGetHover() != nullptr)
    {
        MouseSetCursor("arrow", false);
        m_Hovered = 0;
    }

    // Hovered with a name -- the name as a tooltip keyed on this
    // object, pointing along the view ray through the hotspot's top-left corner 30 pixels up.
    if (m_Hovered == 0)
        return;
    if (m_DisplayName == nullptr)
        return;

    ToolTipHoverInfo info;
    ToolTipHoverInit(&info);
    ToolTipHoverSetCaption(&info, m_DisplayName);
    info.m_IDs = (int)reinterpret_cast<intptr_t>(this);

    // The corner on the Win3D camera's near plane (DAT_0067dc60 /
    // 0067dc64 centre, 0067dc70 / 0067dc74 scale, 0067dc9c znear), turned by its orientation
    // DAT_0067dbfc (FUN_00423b90).
    CSpaceCamera* const cam = Win3DGetCamera();
    Vector local;
    cam->ScreenToNearPlane(local, (float)m_Hotspot->m_ScreenRect.m_Left,
                           (float)(m_Hotspot->m_ScreenRect.m_Top + -0x1e));
    Matrix camOrientation;
    camOrientation = cam->GetWorld();
    Vector world;
    Win3DTransformByMatrix(world, camOrientation, local);

    // Normalised with the sum order (z^2 + x^2) + y^2; 1.0 is DAT_005c75dc.
    double const x = world.x;
    double const y = world.y;
    double const z = world.z;
    double const inv = 1.0 / sqrt(z * z + x * x + y * y);
    info.m_WorldPos[0] = (float)(x * inv);
    info.m_WorldPos[1] = (float)(y * inv);
    info.m_WorldPos[2] = (float)(z * inv);
    info.m_HalfExtents[0] = 0.0f;
    info.m_HalfExtents[1] = 0.0f;
    info.m_HalfExtents[2] = 0.0f;
    info.m_Live = 1;
    NNToolTipFeedHover(&info);
}

void CCharacterObject::PickLods(ICamera* camera)
{
    // FUN_00444f90. The camera distance is 1.0 without an instance.
    float distance = 1.0f;
    const InstanceIndex instance = GetEngineInstance();
    if (instance != INVALID_INSTANCE_INDEX)
    {
        const Vector* const where = DALib::g_Engine->GetInstancePosition(instance);
        float const x = where->x;
        float const y = where->y;
        float const z = where->z;
        const Vector* const eye = camera->GetPosition();
        double const dx = (double)x - eye->x;
        double const dy = (double)y - eye->y;
        double const dz = (double)z - eye->z;
        distance = (float)sqrt(dx * dx + dy * dy + dz * dz);
    }
    float const halfFov = camera->GetHalfFovXDeg();
    // Port-only Hor+: slot 6 is the angle on a 4:3 surface, so the LOD pairs it with the width
    // of that surface and picks what a 4:3 screen of this height would (retail pairs it with the
    // surface width itself).
    float const surfaceWidth = (float)WidescreenEquivalentSurfaceWidth();

    // Per part, the first LOD whose switch distance is not below the adjusted distance (a NaN
    // counts as a hit); none -> -1. With "low_character_lod" and the adjusted distance beyond the
    // 100% switch distance, one LOD coarser, or past the last: the first part keeps its last LOD,
    // the others none. The picks are packed.
    int written = 0;
    int part = 0;
    for (part = 0; part < 4; ++part)
    {
        int const count = m_LOD.m_Counts[part];
        if (count <= 0)
            continue;
        float const adjusted =
            m_LOD.m_Tables[part]->AdjustDistance(distance, halfFov, surfaceWidth);
        int pick = -1;
        int index = 0;
        for (index = 0; index < count; ++index)
        {
            if (!(m_LOD.m_SwitchObject[part][index] < adjusted))
                break;
        }
        if (index < count)
        {
            pick = index;
            if (RtcSlider::IsEnabled("low_character_lod"))
            {
                float const full = m_LOD.m_Tables[part]->GetSwitchDistance(100.0f);
                if (full < adjusted)
                {
                    if (index + 1 < count)
                        pick = index + 1;
                    else if (part == 0)
                        pick = m_LOD.m_Counts[0] - 1;
                    else
                        pick = -1;
                }
            }
        }
        m_LODIDs[written] = pick;
        ++written;
    }
    for (; written < 4; ++written)
        m_LODIDs[written] = -1;
}

void CCharacterObject::DrawOpaque(ICamera* camera)
{
    // LAB_00445150.
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_CHARACTERS) == 0)
        return;
    if (GetGameOption(GAME_OPT_LIKE_PETAL) != 0)
        return;

    // The hotspot follows the room camera; the body's bounding sphere must touch the room
    // camera's view (FUN_0041c8d0).
    ICamera* const roomCamera = GetRoomRuntimeCamera(GetOwner());
    m_Hotspot->UpdateScreenRect(roomCamera);
    float radius = 0.0f;
    Vector center;
    DALib::g_Deform->GetBoundSphere(m_LOD.m_Instance, &radius, &center);
    if (!MiscUtilSphereInView(roomCamera, &center, radius))
        return;
    if (camera == nullptr)
        return;
    const InstanceIndex instance = GetEngineInstance();
    if (instance == INVALID_INSTANCE_INDEX)
        return;

    PickLods(camera);
    float const frameTime = (float)GetClientFrameTimeCapped();
    DALib::g_Deform->SetLOD(m_LOD.m_Instance, frameTime, m_LODIDs);

    // FUN_0044b370.
    float const height = GetFloorHeight();
    GetOwner()->DrawShadow((unsigned long)instance, height, 1);
    GetOwner()->LightObject(this); // FUN_0044ae80
    // The out int is an uninitialised stack slot in retail.
    int drawnLOD = 0;
    DALib::g_Deform->Draw(m_LOD.m_Instance, camera, m_LODIDs, nullptr, &drawnLOD, 0);
}

void CCharacterObject::RestartOwnScript()
{
    // FUN_00445280.
    if (m_OwnScript != nullptr)
    {
        if (m_OwnScriptPlaying != 0)
        {
            m_OwnScript->RestartCurrent();
            return;
        }
        m_OwnScript->Play();
        m_OwnScriptPlaying = 1;
        return;
    }
    // The idle script, unless it already is the own one.
    char const* const idleScript = m_Props.GetScript();
    if (idleScript != nullptr && m_OwnScriptName != nullptr &&
        _stricmp(idleScript, m_OwnScriptName) == 0) // DACOM stricmp
    {
        return;
    }
    if (m_OwnScript != nullptr)
    {
        g_GFScriptManager.DestroySequence(m_OwnScript);
        m_OwnScript = nullptr;
        m_OwnScriptPlaying = 0;
        MallocStrfree(&m_OwnScriptName);
    }
    MallocStrcpy(&m_OwnScriptName, idleScript);
    m_OwnScript = CreateOwnScript(idleScript, 0);
    if (m_ScriptState != CHARACTER_SCRIPT_OWN)
        return;
    if (m_OwnScript == nullptr)
        return;
    m_OwnScript->Play();
    m_OwnScriptPlaying = 1;
}

GFScriptSequence* CCharacterObject::CreateOwnScript(char const* scriptName, unsigned char spatial)
{
    // FUN_00445340.
    if (scriptName == nullptr || scriptName[0] == '\0')
        return nullptr;

    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(GetOwner(), 0);
    if (sequence == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_ObjectDeformableCpp, 0x453,
              "Cannot allocate thorn script\n");
        return sequence;
    }

    // The play frame starts at the identity.
    // ThornScriptLoad in retail (FUN_00445340); the port refuses a path outside the data folder.
    IScriptEngine* const engine = GFLoadScriptEngine(scriptName);
    // Retail goes on with a null engine (AddScript faults at 00454f08, and a played own script
    // would fault in GFScript::Advance, 0044f9e9). The port makes no own script then, as for an
    // empty name.
    if (engine == nullptr)
    {
        g_GFScriptManager.DestroySequence(sequence);
        return nullptr;
    }
    Csys const scriptFrame = ThornScriptGetCsys(engine, nullptr);
    Csys frame;
    frame.m_Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(frame.m_Orient);

    // On a placement, the placement's frame taken back through the
    // script's own (FUN_00435c90: Placement * ScriptFrame^-1), and its name.
    char const* placementName = nullptr;
    if (m_Placement != nullptr)
    {
        Csys const placementFrame = m_Placement->m_Frame;
        placementName = m_Placement->m_Name;
        frame = placementFrame * scriptFrame.GetInverse();
    }

    // This character in the mirror; the sequence binds the mirror's first.
    sequence->AddScript(scriptName, SCRIPT_ENTRY_PLAIN, &frame, engine);
    sequence->AddMirror(this, nullptr);
    sequence->SetBindMode(1);
    sequence->SetOwnScript(1);
    sequence->SetLoop(1);
    sequence->SetLetterbox(0);
    sequence->SetApplySpatial(spatial);
    sequence->SetRestoreCamera(0);
    sequence->SetHoldTime(0);
    sequence->SetPriority(0);
    sequence->SetCallback(nullptr);
    sequence->SetCallbackA(nullptr);
    sequence->SetCallbackB(nullptr);
    if (placementName != nullptr)
        sequence->SetName(placementName);
    return sequence;
}

void CCharacterObject::SetOwnScript(char const* scriptName, unsigned char spatial)
{
    // FUN_00445580.
    if (scriptName != nullptr && m_OwnScriptName != nullptr &&
        _stricmp(scriptName, m_OwnScriptName) == 0) // DACOM stricmp
    {
        return;
    }
    if (m_OwnScript != nullptr)
    {
        g_GFScriptManager.DestroySequence(m_OwnScript);
        m_OwnScript = nullptr;
        m_OwnScriptPlaying = 0;
        MallocStrfree(&m_OwnScriptName);
    }
    MallocStrcpy(&m_OwnScriptName, scriptName);
    m_OwnScript = CreateOwnScript(scriptName, spatial);
    if (m_ScriptState != CHARACTER_SCRIPT_OWN)
        return;
    if (m_OwnScript == nullptr)
        return;
    m_OwnScript->Play();
    m_OwnScriptPlaying = 1;
}

void CCharacterObject::UpdateHotspotEnabled()
{
    // FUN_00445a60: no behaviour (+0x1b0 == -1) and no role -> disabled.
    if (m_Props.GetBehaviorID() == 0xffffffff && m_Role == CHARACTER_ROLE_NONE)
    {
        m_Hotspot->m_Enabled = 0;
        return;
    }
    m_Hotspot->m_Enabled = 1;
}

void CCharacterObject::OnHotspotEnter(unsigned long /*Cookie*/, int const* /*Point*/)
{
    // FUN_00445a90. Not while a window holds the mouse.
    if (Win3DAnyCaptured())
        return;
    m_Hovered = 1;
    char const* cursor = "talk_blowoff";
    if (m_Role == CHARACTER_ROLE_TRADER)
        cursor = "talk_commodity_dealer";
    else if (m_Role == CHARACTER_ROLE_SHIP_DEALER)
        cursor = "talk_ship_dealer";
    else if (m_Role == CHARACTER_ROLE_EQUIPMENT_DEALER)
        cursor = "talk_equip_dealer";

    // With a behaviour the room knows, the cursor by its kind; an unknown kind keeps the role's
    // cursor.
    unsigned const behaviorID = m_Props.GetBehaviorID();
    if (behaviorID != 0xffffffff)
    {
        MetaNode<ScriptBehavior>* const node =
            FindBehaviorNode(GetClientLocationRoomScriptBehaviors(GetOwner()->GetRoomID()),
                             behaviorID);
        if (node != nullptr && node->data != nullptr)
        {
            ScriptBehavior const* const behavior = node->data;
            if (behavior->GetGenericScript() == 0)
            {
                cursor = "talk_story";
            }
            else
            {
                unsigned const kind = behavior->GetDialogType();
                if (kind == DIALOG_BLOWOFF)
                    cursor = "talk_blowoff";
                else if (kind == DIALOG_BRIBE)
                    cursor = "talk_bribe";
                else if (kind == DIALOG_RUMOR)
                    cursor = "talk_rumor";
                else if (kind == DIALOG_MISSION)
                    cursor = "talk_mission";
                else if (kind == DIALOG_INFO)
                    cursor = "talk_info";
                else if (kind == DIALOG_STORY)
                    cursor = "talk_story";
            }
        }
    }
    MouseSetCursor(cursor, false);
}

void CCharacterObject::OnHotspotLeave(unsigned long /*Cookie*/, int const* /*Point*/)
{
    // FUN_00445be0. NNToolTipHideGlobal is FUN_004be390.
    if (Win3DAnyCaptured())
        return;
    MouseSetCursor("arrow", false);
    m_Hovered = 0;
    NNToolTipHideGlobal();
}

void CCharacterObject::OnHotspotClick(unsigned long cookie, int const* point)
{
    // FUN_00445c10. Not while a window holds the mouse.
    if (Win3DAnyCaptured())
        return;
    OnHotspotLeave(cookie, point); // slot 11

    // The character's faction (+0x164) marked met in the visit map (flags | 0x41, the server
    // told) unless bit 0 is already set.
    unsigned const faction = m_Props.GetFactionID();
    if (faction != 0xffffffff)
    {
        unsigned char flags = 0;
        GetPlayerVisitFlagsRetail(faction, &flags, 0, 0);
        if ((flags & 1) == 0)
            SetPlayerVisitFlagsRetail(faction, (unsigned char)(flags | 0x41), true);
    }

    // The NavBar may take the click; a character under a script's control does nothing.
    if (NavBarCharacterClicked(this, m_Role))
        return;
    if (m_ScriptState != CHARACTER_SCRIPT_OWN)
        return;

    // With a behaviour, its script (FUN_00435dd0, the dealer opened when it stops) and the
    // server told (IServer slot 41).
    if (m_Props.GetBehaviorID() != 0xffffffff)
    {
        StartCharacterBehaviorScript(this, GetOwner(), m_Placement, m_Props.GetBehaviorID(),
                                     &OnBehaviorScriptStopped, this);
        GetLocalServerInterface()->GFObjSelect(m_Props.GetKey(),
                                               GetPlayerConnectionID());
        return;
    }
    OpenRoleDealer(m_Role);
}

void CCharacterObject::TakeOverForScript(unsigned char keepOwnScript)
{
    // FUN_004454e0.
    if (keepOwnScript == 0)
    {
        if (m_OwnScript != nullptr)
        {
            g_GFScriptManager.DestroySequence(m_OwnScript);
            m_OwnScript = nullptr;
            m_OwnScriptPlaying = 0;
            MallocStrfree(&m_OwnScriptName);
        }
        m_ScriptState = CHARACTER_SCRIPT_TAKEN_OVER;
    }
    SetNoUpdate(1);
}

void CCharacterObject::ResetScriptState(unsigned char release)
{
    // FUN_00445540. +0x04 is written before the branch.
    SetNoUpdate(0);
    if (release == 0)
    {
        m_ScriptState = CHARACTER_SCRIPT_RELEASED;
        return;
    }
    m_OwnScript = nullptr;
    m_OwnScriptPlaying = 0;
    MallocStrfree(&m_OwnScriptName);
}

long CCharacterObject::FindPart(char const* partName)
{
    // FUN_00445620. With no unused entry the hit goes to entry 0. The name is replaced with CRT
    // free / _strdup, not the malloc_str* pair.
    int unused = -1;
    int index = 0;
    for (; index < PART_CACHE_ENTRIES; ++index)
    {
        PartCacheEntry const& entry = m_Parts[index];
        if (entry.used != 0 && entry.name != nullptr && _stricmp(entry.name, partName) == 0 &&
            entry.part != -1)
            return entry.part;
        if (unused < 0 && entry.used == 0)
            unused = index;
    }
    if (unused < 0)
        unused = 0;

    long const part = CompoundInstanceFindFirstName(
        GetEngineInstance(), partName);
    if (part != -1)
    {
        PartCacheEntry& entry = m_Parts[unused];
        entry.part = part;
        if (entry.name != nullptr)
        {
            std::free(entry.name);
            entry.name = nullptr;
        }
        entry.name = _strdup(partName);
        entry.used = 1;
    }
    return part;
}

void CCharacterObject::AddMotionHandle(int handle)
{
    // FUN_004456e0.
    if (handle != -1)
        ++m_ActiveMotions;
}

void CCharacterObject::RemoveMotionHandle(int handle)
{
    // FUN_004456f0.
    if (handle != -1)
        --m_ActiveMotions;
}

void CCharacterObject::AddAimHandle(void* handle)
{
    // FUN_00445700.
    if (reinterpret_cast<intptr_t>(handle) != -1)
        ++m_ActiveAims;
}

void CCharacterObject::RemoveAimHandle(void* handle)
{
    // FUN_00445710.
    if (reinterpret_cast<intptr_t>(handle) != -1)
        --m_ActiveAims;
}

void CCharacterObject::ReplaceProps(CharacterProperties const& props)
{
    m_Props.Destroy();
    m_Props = props;
}

char const* CCharacterObject::ResolveBgcsContextToken(char const* templateName) const
{
    // FUN_00445720. Every exit returns DAT_00668848. Retail's Universe::IBase calls go through
    // its vtable (+0x04 nickname, +0x14 BGCS_base_run_by); the port's IBase publishes the same
    // two strings as fields.

    // DAT_005cbb64 / DAT_005cbb5c.
    int const gender = GetCostumeDescriptions()->GetCostumeGender(m_Props.GetCost());
    if (gender == GENDER_MALE)
        strcpy(g_BgcsContextBuffer, "gcs_ml_");
    else if (gender == GENDER_FEMALE)
        strcpy(g_BgcsContextBuffer, "gcs_fm_");
    else
    {
        g_BgcsContextBuffer[0] = '\0';
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_ObjectDeformableCpp, 0x51f,
              "Invalid gender for character, cannot find GCS voice profile message name\n");
    }

    unsigned const baseID = GetOwner()->GetBaseID(); // [[this+8]+0x34]

    if (_stricmp(templateName, "$BGCS_Base_Name") == 0)
    {
        // A trailing "_base" is dropped when the whole buffer is longer.
        strcat(g_BgcsContextBuffer, "W02aF_");
        strcat(g_BgcsContextBuffer, Universe::GetBase(baseID)->m_Nickname);
        int const length = (int)strlen(g_BgcsContextBuffer);
        int const suffixLength = (int)strlen("_base");
        if (length <= suffixLength)
            return g_BgcsContextBuffer;
        char* const suffix = g_BgcsContextBuffer + (length - suffixLength);
        if (_stricmp(suffix, "_base") != 0)
            return g_BgcsContextBuffer;
        *suffix = '\0';
        return g_BgcsContextBuffer;
    }

    if (_stricmp(templateName, "$BGCS_Base_Run_By") == 0)
    {
        // An empty BGCS_base_run_by is reported with a second get_base for the nickname.
        char const* const runBy = Universe::GetBase(baseID)->GetBgcsBaseRunBy();
        strcat(g_BgcsContextBuffer, runBy);
        if (runBy[0] != '\0')
            return g_BgcsContextBuffer;
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: No BGCS_base_run_by specified for base %s, cannot resolve "
              "voice profile message %s\n",
              g_ObjectDeformableCpp, 0x54a, Universe::GetBase(baseID)->m_Nickname, templateName);
        return g_BgcsContextBuffer;
    }

    // DAT_005cba3c / DAT_005cba44.
    char const* prefix = nullptr;
    if (_stricmp(templateName, "$BGCS_My_Faction_ML") == 0 ||
        _stricmp(templateName, "$BGCS_My_Faction_FM") == 0)
    {
        prefix = "D06aG_";
    }
    else if (_stricmp(templateName, "$BGCS_Faction_Rebuff_ML") == 0 ||
             _stricmp(templateName, "$BGCS_Faction_Rebuff_FM") == 0)
    {
        prefix = "A03aG_";
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Unknown GCS generic voice profile message %s\n",
              g_ObjectDeformableCpp, 0x571, templateName);
        return g_BgcsContextBuffer;
    }

    // The faction nickname of +0x164.
    strcat(g_BgcsContextBuffer, prefix);
    FixedString<16> nickname;
    nickname.length = 0;
    nickname.data[0] = '\0';
    Reputation::GetNickname(nickname, m_Props.GetFactionID());
    strcat(g_BgcsContextBuffer, nickname.data);
    return g_BgcsContextBuffer;
}

// ============================================================================================
// Free functions
// ============================================================================================

void ReleaseSharedCharacterLOD()
{
    // FUN_00443e90.
    if (g_SharedCharacterLOD.m_Instance != nullptr)
        DALib::g_Deform->Destroy(g_SharedCharacterLOD.m_Instance);
    g_SharedCharacterLOD.m_Instance = nullptr;
    int index = 0;
    for (index = 0; index < 4; ++index)
    {
        g_SharedCharacterLOD.m_Counts[index] = 0;
        g_SharedCharacterLOD.m_Tables[index] = nullptr;
    }
}

CCharacterObject* CreateCharacterObject(CharacterProperties const& props, CharPlaceInfo* placement,
                                        int placementIndex, CRoomRuntime* owner,
                                        unsigned char scriptSpatial, Csys const& frame)
{
    // FUN_00435b80.
    CharacterDesc desc;
    desc.props = props;
    desc.placement = placement;
    desc.placementIndex = placementIndex;
    desc.scriptSpatial = scriptSpatial;
    desc.pos = frame.m_Pos;
    desc.orient = frame.m_Orient;
    // operator new(0x3b0); a failed allocation gives null.
    CCharacterObject* const character = new (std::nothrow) CCharacterObject(owner, desc);
    return character;
}

void StartCharacterBehaviorScript(CCharacterObject* character, CRoomRuntime* room,
                                  CharPlaceInfo const* placement, unsigned behaviorKey,
                                  void(__cdecl* callback)(void*, void*, unsigned char),
                                  void* callbackA)
{
    // FUN_00435dd0. The lookup is FUN_0043ad50 + FUN_00437020.
    unsigned const roomID = (room != nullptr) ? room->GetRoomID() : 0;
    char const* const placementName = (placement != nullptr) ? placement->m_Name : nullptr;
    MetaNode<ScriptBehavior>* const node =
        FindBehaviorNode(GetClientLocationRoomScriptBehaviors(roomID), behaviorKey);
    if (node == nullptr)
        return;
    ScriptBehavior const* const behavior = node->data;
    if (behavior == nullptr)
        return;

    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(room, 0);
    if (sequence == nullptr)
        return;

    // Each of the behaviour's scripts with a file, at the identity.
    Csys frame;
    frame.m_Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(frame.m_Orient);
    int index = 0;
    for (index = 0; index < behavior->GetStringArray2Count(); ++index)
    {
        char const* const file = behavior->GetStringArray2()[index];
        if (file == nullptr || file[0] == '\0')
            continue;
        sequence->AddScript(file, (int)behavior->GetStringArray2Dword()[index], &frame,
                            nullptr);
    }

    sequence->SetDialog((int)behavior->GetDialogType(), (int)behavior->GetOfferID(),
                        (int)behavior->GetOfferKind(), behavior->GetNameFmtStr(),
                        behavior->GetDescFmtStr());

    // +0x14 set -- this character alone, bound as the mirror's first;
    // clear -- the listed characters by key under their names, bound by name.
    int bindMode = 0;
    if (behavior->GetBindSingleCharacter() != 0)
    {
        sequence->AddMirror(character, nullptr);
        bindMode = 1;
    }
    else
    {
        bindMode = 2;
        for (index = 0; index < behavior->GetIDArrayCount(); ++index)
        {
            char const* const name = behavior->GetStringArray()[index];
            CCharacterObject* const listed =
                room->FindCharacterByKey(behavior->GetIDArray()[index]);
            sequence->AddMirror(listed, name);
        }
    }

    // A dealer role's script (trader, ship dealer, equipment dealer) counts as a transition.
    sequence->SetBindMode(bindMode);
    sequence->SetLetterbox(1);
    sequence->SetApplySpatial(behavior->GetApplySpatial());
    sequence->SetName(placementName);
    sequence->SetPriority(0);
    sequence->SetCallback(callback);
    sequence->SetCallbackB(nullptr);
    sequence->SetDuckAmbient(1);
    sequence->SetDuckMusic(1);
    sequence->SetCallbackA(callbackA);
    sequence->SetLocation(behavior->GetRelocateLocationID());
    sequence->SetSkippable(behavior->GetGenericScript());
    sequence->SetRTCID(behavior->GetRTCID());
    int const role = character->GetRole();
    sequence->SetTransition((role == CHARACTER_ROLE_TRADER || role == CHARACTER_ROLE_SHIP_DEALER ||
                             role == CHARACTER_ROLE_EQUIPMENT_DEALER)
                                ? 1
                                : 0);
    sequence->Play();
}

void PlacePlayerAtSetpoint(char const* setpointName)
{
    // FUN_00435cf0. The room runtime (FUN_0043a460) and the RoomData (FUN_0043a3d0) are not
    // null-tested.
    CRoomRuntime* const runtime = GetClientCurrentLocationRuntime();
    RoomData* const room = LookupClientLocationRoom(GetClientLocationCurrentRoom());

    // The setpoint vector (+0x164) size is re-read every pass.
    SetpointInfo const* found = nullptr;
    size_t index = 0;
    for (index = 0; index < room->GetSetpoints().size(); ++index)
    {
        SetpointInfo const* const setpoint = room->GetSetpoints()[index];
        if (_stricmp(setpoint->m_Name, setpointName) == 0) // DACOM stricmp
        {
            found = setpoint;
            break;
        }
    }
    if (found == nullptr)
        return;

    Vector pos = found->m_Frame.m_Pos;
    Matrix orient = found->m_Frame.m_Orient;

    // FUN_00449cd0.
    CCharacterObject* const player = runtime->PlayerCharacter();
    if (player == nullptr)
        return;
    void* const instance = player->GetLOD().m_Instance;
    DALib::g_Deform->SetPosePos(instance, &pos);
    DALib::g_Deform->SetPoseOri(instance, &orient);
    player->SetFloorHeight(pos.y);
}
