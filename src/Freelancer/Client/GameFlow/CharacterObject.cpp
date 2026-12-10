// CharacterObject: a person in a base as a room object (deformable body, accessories,
// hotspot, idle and behaviour scripts), and the character hotspot. The classes are declared
// in CharacterObject.h.
//
// Retail: freelancer.exe, Client\gf\ObjectDeformable.cpp.

#include "CharacterObject.h"

#include "Interface/Controls/CargoBarControl.h"
#include "Common/CliArch.h"
#include "Core/GameOptions.h"
#include "GameFlow/Thorn/Script.h"
#include "Core/FrameTimer.h"
#include "Core/Player.h"
#include "Common/Mouse.h"
#include "LocationController.h"
#include "MirrorPropertyBucket.h"
#include "Common/MiscUtil.h"
#include "NavBar.h"
#include "RoomControlHotspot.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Space/PlayerSpawn.h"
#include "Network/ServerConnect.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Core/Widescreen.h"      // port-only (Hor+)
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "Deformable2/IDeformable.h"
#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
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

    // rand()'s range onto [0, 1): 1 / 32768.
    const float RAND_SCALE = 1.0f / 32768.0f;

    // ResolveBgcsContextToken's result buffer; every exit returns its address. That function is
    // its only reader and writer.
    char g_BgcsContextBuffer[256];

    // The body every "pc" character shares; it starts zeroed.
    CharacterLODSet g_SharedCharacterLOD;

    // The dealer screen a role opens (CNavBar::OpenButton); the bartender and no role open
    // nothing.
    void OpenRoleDealer(int role)
    {
        if (role == CHARACTER_ROLE_BARTENDER)
            return;
        if (role == CHARACTER_ROLE_TRADER)
            CNavBar::OpenButton(HOTSPOT_START_DEALER);
        else if (role == CHARACTER_ROLE_SHIP_DEALER)
            CNavBar::OpenButton(HOTSPOT_START_SHIP_DEALER);
        else if (role == CHARACTER_ROLE_EQUIPMENT_DEALER)
            CNavBar::OpenButton(HOTSPOT_START_EQUIP_DEALER);
    }

    // The stop callback of a click's behaviour script: a is the
    // character (the sequence's callback context).
    // Retail: 0x00445d30
    void __cdecl OnBehaviorScriptStopped(void* a, void* /*b*/, unsigned char /*arg*/)
    {
        OpenRoleDealer(static_cast<CCharacterObject*>(a)->GetRole());
    }

    // The first node whose behaviour has key, or null.
    // Retail: 0x00437020
    MetaNode<ScriptBehavior>* FindBehaviorNode(MirrorPropertyBucket<ScriptBehavior>* bucket,
                                                unsigned key)
    {
        MetaNode<ScriptBehavior>* cursor = nullptr;
        while (bucket->List.Traverse(cursor, true))
        {
            if ((unsigned)cursor->Data->BehaviorID == key)
                return cursor;
        }
        return nullptr;
    }
} // namespace

// Build the deformable from the four bodyparts (0 body, 1 head,
// 2 left hand, 3 right hand) and read back its LOD switch table.
// Retail: 0x00443b60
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
        entries[index].LODCount = 0;
        entries[index].LODs = nullptr;
        entries[index].Field08 = 0;
        entries[index].Path = nullptr;
        entries[index].Flags = 0;
        entries[index].LODLimit = 0xFFFFFFFF;
    }

    // One entry per bodypart with a mesh; with FileSystem and Name zeroed Deformable2 opens
    // the part by Path.
    DeformLODDesc lodSlots[4][16];
    char paths[4][0x400];
    int count = 0;
    for (index = 0; index < 4; ++index)
    {
        Bodypart const* const part = bodyParts[index];
        if (part == nullptr || part->Mesh.empty())
            continue;
        strcpy(paths[count], GetFullFilename(part->Mesh.c_str()));
        int lod = 0;
        for (lod = 0; lod < 16; ++lod)
        {
            lodSlots[count][lod].FileSystem = nullptr;
            lodSlots[count][lod].Name = nullptr;
        }
        entries[count].LODCount = 16;
        entries[count].LODs = lodSlots[count];
        entries[count].Field08 = 0;
        entries[count].Path = paths[count];
        entries[count].Flags = partFlags;
        entries[count].LODLimit = (index == 0) ? 0xFFFFFFFF : childLODLimit;
        ++count;
    }

    DeformPartTable table;
    table.Count = count;
    table.Entries = entries;
    RefreshLoadingProgress();

    // A material-library reference per bodypart mesh while the body loads.
    Archetype::CliMaterialEntry* materials[4];
    for (index = 0; index < 4; ++index)
    {
        Bodypart const* const part = bodyParts[index];
        if (part == nullptr || part->Mesh.empty())
            continue;
        materials[index] = Archetype::ResolveMaterialEntry(part->Mesh.c_str(), true,
                                                           0xffffffff);
    }
    RefreshLoadingProgress();

    DALib::g_Deform->Create(&Instance, &table, nullptr, nullptr, nullptr);
    RefreshLoadingProgress();

    for (index = 0; index < 4; ++index)
    {
        Bodypart const* const part = bodyParts[index];
        if (part == nullptr || part->Mesh.empty())
            continue;
        Archetype::ReleaseMaterialEntrySlot(&materials[index]);
    }
    RefreshLoadingProgress();

    // Per bodypart, the LOD count the part came back with and each
    // LOD's switch distance (DetailSwitchTable::GetSwitchDistance(fraction * 100.0)); the
    // last one is the table's distance at 0. A part without a mesh gets 0 and no table.
    int entryIndex = 0;
    for (index = 0; index < 4; ++index)
    {
        Bodypart const* const part = bodyParts[index];
        if (part == nullptr || part->Mesh.empty())
        {
            Counts[index] = 0;
            Tables[index] = nullptr;
            continue;
        }
        int const lodCount = entries[entryIndex].LODCount;
        Counts[index] = lodCount;
        int lod = 0;
        for (lod = 0; lod < lodCount; ++lod)
        {
            DetailSwitchTable* const detailSwitchTable = part->SwitchTable;
            float const fraction = (float)(
                (double)entries[entryIndex].LODs[lod].Fraction * 100.0);
            SwitchObject[index][lod] = detailSwitchTable->GetSwitchDistance(fraction);
            Tables[index] = detailSwitchTable;
        }
        if (Counts[index] > 0)
            SwitchObject[index][Counts[index] - 1] = part->SwitchTable->GetSwitchDistance(0.0f);
        ++entryIndex;
    }
}

// ============================================================================================
// CharacterDesc
// ============================================================================================

// Retail: 0x00443a90
CharacterDesc::CharacterDesc()
    : Placement(nullptr)
    , PlacementIndex(-1)
    , ScriptSpatial(0)
{
    Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(Orient);
}

// Retail: 0x00443b10
CharacterDesc::~CharacterDesc()
{
    Props.Destroy();
}

// ============================================================================================
// CCharacterHotspot
// ============================================================================================

CCharacterHotspot::CCharacterHotspot()
    : m_Character(nullptr)
    , m_Offscreen(0)
{
}

// Retail: 0x00444960
CCharacterHotspot::~CCharacterHotspot()
{
}

// Retail: 0x00555f60
void CCharacterHotspot::UpdateScreenRect(ICamera* camera)
{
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
        ScreenRect.Left = 0;
        ScreenRect.Top = 0;
        ScreenRect.RectWidth = 0;
        ScreenRect.RectHeight = 0;
        return;
    }

    // The float constants 0.6f and 1.2f are widened to double.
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
    ScreenRect.Left = left;
    ScreenRect.Top = top;
    ScreenRect.RectWidth = width;
    ScreenRect.RectHeight = height;
}

// ============================================================================================
// CCharacterObject
// ============================================================================================

// Retail: 0x00444060
CCharacterObject::PartCacheEntry::PartCacheEntry()
    : Name(nullptr)
    , Part(-1)
    , Used(0)
{
}

// Retail: 0x00444080
CCharacterObject::PartCacheEntry::~PartCacheEntry()
{
    // The name is freed, not cleared.
    Part = -1;
    if (Name != nullptr)
        free(Name);
    Used = 0;
}

// Retail: 0x00443ed0
CCharacterObject::CCharacterObject(CRoomRuntime* inOwner, CharacterDesc const& desc)
    : CRoomObject(inOwner)
{
    m_LOD.Instance = nullptr;
    int index = 0;
    for (index = 0; index < 4; ++index)
    {
        m_LOD.Counts[index] = 0;
        m_LOD.Tables[index] = nullptr;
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

// Retail: 0x004440c0
CCharacterObject::~CCharacterObject()
{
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
        if (m_LOD.Instance != nullptr)
            DALib::g_Deform->Destroy(m_LOD.Instance);
        m_LOD.Instance = nullptr;
        for (index = 0; index < 4; ++index)
        {
            m_LOD.Counts[index] = 0;
            m_LOD.Tables[index] = nullptr;
        }
    }
    if (m_Hotspot != nullptr)
    {
        delete m_Hotspot;
        m_Hotspot = nullptr;
    }
    // The members' destructors and ~CRoomObject follow.
}

// Retail: 0x00444290
void CCharacterObject::Load(CharacterDesc const& desc)
{
    // A "pc" record (CharType SETPOINT_CHAR_PC) shares the one body.
    RefreshLoadingProgress();
    m_Props = desc.Props;
    m_Placement = desc.Placement;
    m_PlacementIndex = desc.PlacementIndex;
    m_SharedDeform = (m_Props.CharType == SETPOINT_CHAR_PC) ? 1 : 0;
    m_Role = CHARACTER_ROLE_NONE;

    // The role from the placement's setpoint segment.
    if (m_Placement != nullptr)
    {
        SetpointProperties setpoint;
        setpoint.ExtractFromName(m_Placement->Name);
        if (_stricmp(setpoint.Segment, "bartender") == 0) // DACOM stricmp
            m_Role = CHARACTER_ROLE_BARTENDER;
        else if (_stricmp(setpoint.Segment, "trader") == 0)
            m_Role = CHARACTER_ROLE_TRADER;
        else if (_stricmp(setpoint.Segment, "shipdealer") == 0)
            m_Role = CHARACTER_ROLE_SHIP_DEALER;
        else if (_stricmp(setpoint.Segment, "equipment") == 0)
            m_Role = CHARACTER_ROLE_EQUIPMENT_DEALER;
    }

    // The head is costume part 0, the body part 1.
    CostumeDescriptions const* const descs = GetCostumeDescriptions();
    Bodypart const* bodyParts[4];
    bodyParts[1] = descs->FindBodypart(1, m_Props.Cost.PartIDs[0]);
    bodyParts[0] = descs->FindBodypart(0, m_Props.Cost.PartIDs[1]);
    bodyParts[2] = descs->FindBodypart(2, m_Props.Cost.PartIDs[2]);
    bodyParts[3] = descs->FindBodypart(3, m_Props.Cost.PartIDs[3]);
    Accessory const* accessories[MAX_ACCESSORIES];
    int index = 0;
    for (index = 0; index < (int)m_Props.Cost.AccessoryCount; ++index)
        accessories[index] = descs->FindAccessory(m_Props.Cost.AccessoryIDs[index]);

    // The body -- built for this character, or the shared one (built the first time) copied in.
    if (m_SharedDeform == 0)
    {
        m_LOD.BuildDeformable(bodyParts);
    }
    else
    {
        if (g_SharedCharacterLOD.Instance == nullptr)
            g_SharedCharacterLOD.BuildDeformable(bodyParts);
        m_LOD.Instance = g_SharedCharacterLOD.Instance;
        for (index = 0; index < 4; ++index)
        {
            m_LOD.Counts[index] = g_SharedCharacterLOD.Counts[index];
            m_LOD.Tables[index] = g_SharedCharacterLOD.Tables[index];
            int lod16 = 0;
            for (lod16 = 0; lod16 < 16; ++lod16)
                m_LOD.SwitchObject[index][lod16] = g_SharedCharacterLOD.SwitchObject[index][lod16];
        }
    }

    // With a root bone, the pose and the height (SetFloorHeight with the position's y).
    int bone = -1;
    DALib::g_Deform->GetFirstBone(m_LOD.Instance, &bone);
    if (bone != -1)
    {
        DALib::g_Deform->SetPosePos(m_LOD.Instance, &desc.Pos);
        SetFloorHeight(desc.Pos.y);
        DALib::g_Deform->SetPoseOri(m_LOD.Instance, &desc.Orient);
    }
    m_Hardpoints.AnalyzeInstance(bone);
    RefreshLoadingProgress();

    // Each accessory with a mesh: loaded (the material entries into MaterialEntries) and its
    // AccessoryHardpoint connected to the body's CharacterHardpoint when both exist.
    for (index = 0; index < (int)m_Props.Cost.AccessoryCount; ++index)
    {
        Accessory const* const found = accessories[index];
        if (found == nullptr || found->Mesh.empty())
            continue;

        Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> paths;
        paths.Cookie = 0;
        paths.Begin = nullptr;
        paths.End = nullptr;
        paths.Capacity = nullptr;
        std::list<std::string>::const_iterator it = found->Materials.begin();
        for (; it != found->Materials.end(); ++it)
        {
            CacheString name;
            name.Clear();
            name.Value = StringAlloc(it->c_str(), true);
            Archetype::PushMaterialPathPair(&paths, name.Value, 0xffffffff);
        }

        const InstanceIndex instance = MiscUtilLoadEngineInstance(found->Mesh.c_str(), DALib::g_DataFileSystem,
                                                          nullptr, nullptr, &paths,
                                                          &MaterialEntries, nullptr);
        m_AccessoryInstances[index] = reinterpret_cast<long>(instance);
        m_AccessoryHardpoints[index].AnalyzeInstance(m_AccessoryInstances[index]);
        if (m_AccessoryInstances[index] != -1)
        {
            char const* const characterHP = found->CharacterHardpoint.c_str();
            char const* const accessoryHP = found->AccessoryHardpoint.c_str();
            int const characterIndex = m_Hardpoints.FindName(characterHP);
            int const accessoryIndex = m_AccessoryHardpoints[index].FindName(accessoryHP);
            if (characterIndex != -1 && accessoryIndex != -1)
            {
                NameKey accessoryKey;
                accessoryKey.Name = accessoryHP;
                accessoryKey.CRC = DACOM_CRC::GetCRC32(accessoryHP);
                NameKey characterKey;
                characterKey.Name = characterHP;
                characterKey.CRC = DACOM_CRC::GetCRC32(characterHP);
                const InstanceIndex accessoryPart = m_AccessoryHardpoints[index].GetInstance(accessoryIndex);
                const InstanceIndex characterPart =
                    m_Hardpoints.GetInstance(characterIndex);
                DALib::g_Hardpoint->ConnectHardpoints(characterPart, &characterKey, accessoryPart,
                                                    &accessoryKey);
            }
        }
        delete[] paths.Begin;
    }

    m_AccessoryCount = (int)m_Props.Cost.AccessoryCount;
    RefreshLoadingProgress();

    // The hotspot is enabled only with a behaviour or a role (UpdateHotspotEnabled).
    m_Hotspot = new CCharacterHotspot();
    m_Hotspot->SetCharacter(this);
    m_Hotspot->Enabled = 1;
    m_Hotspot->Owner = this;
    m_Hotspot->Cookie = 0;
    UpdateHotspotEnabled();

    // The record's ids, else its wide name.
    m_DisplayName = nullptr;
    if (m_Props.NameIDs != 0)
        MiscUtilLoadIDsCopy(&m_DisplayName, m_Props.NameIDs);
    else
        MallocWstrcpy(&m_DisplayName, m_Props.NameWide);

    // No self-update until the room starts it; the idle script (m_Props.Script) becomes the own
    // script unless it already is.
    NoUpdate = 1;
    unsigned char const spatial = desc.ScriptSpatial;
    char const* const idleScript = m_Props.Script;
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

    // One full step, then a random fraction when it is above 0.
    if (m_OwnScript != nullptr)
        m_OwnScript->AdvanceCurrent(1.0f);
    float const random = (float)rand() * RAND_SCALE;
    if (m_OwnScript != nullptr && random > 0.0f)
        m_OwnScript->AdvanceCurrent(random);

    RenderMode = ROOM_RENDER_MESH;
    LightGroup = 0;
    Layer = 0;
}

// Retail: 0x00444970
InstanceIndex CCharacterObject::GetEngineInstance()
{
    // GetFirstBone into an int that starts at -1.
    int bone = -1;
    DALib::g_Deform->GetFirstBone(m_LOD.Instance, &bone);
    return (intptr_t)bone;
}

// Retail: 0x004449a0
void CCharacterObject::SetFloorHeight(float value)
{
    DALib::g_Deform->SetHeight(m_LOD.Instance, value);
    FloorHeight = value;
    m_PoseDirty = 1;
}

// Retail: 0x004449d0
void CCharacterObject::Update(double deltaSeconds)
{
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
        NoUpdate = 1;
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

    // While anything moves, the mixer walk and the instance update.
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
    info.IDs = (int)reinterpret_cast<intptr_t>(this);

    // The corner on the Win3D camera's near plane, turned by its orientation.
    CSpaceCamera* const cam = Win3DGetCamera();
    Vector local;
    cam->ScreenToNearPlane(local, (float)m_Hotspot->ScreenRect.Left,
                           (float)(m_Hotspot->ScreenRect.Top + -0x1e));
    Matrix camOrientation;
    camOrientation = cam->WorldXform.rotation;
    Vector world;
    Win3DTransformByMatrix(world, camOrientation, local);

    // Normalised with the sum order (z^2 + x^2) + y^2.
    double const x = world.x;
    double const y = world.y;
    double const z = world.z;
    double const inv = 1.0 / sqrt(z * z + x * x + y * y);
    info.WorldPos[0] = (float)(x * inv);
    info.WorldPos[1] = (float)(y * inv);
    info.WorldPos[2] = (float)(z * inv);
    info.HalfExtents[0] = 0.0f;
    info.HalfExtents[1] = 0.0f;
    info.HalfExtents[2] = 0.0f;
    info.Live = 1;
    NNToolTipFeedHover(&info);
}

// Retail: 0x00444f90
void CCharacterObject::PickLods(ICamera* camera)
{
    // The camera distance is 1.0 without an instance.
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
    // Port-only Hor+: GetHalfFovXDeg is the angle on a 4:3 surface, so the LOD pairs it with
    // the width of that surface and picks what a 4:3 screen of this height would (the original
    // pairs it with the surface width itself).
    float const surfaceWidth = (float)WidescreenEquivalentSurfaceWidth();

    // Per part, the first LOD whose switch distance is not below the adjusted distance (a NaN
    // counts as a hit); none -> -1. With "low_character_lod" and the adjusted distance beyond the
    // 100% switch distance, one LOD coarser, or past the last: the first part keeps its last LOD,
    // the others none. The picks are packed.
    int written = 0;
    int part = 0;
    for (part = 0; part < 4; ++part)
    {
        int const count = m_LOD.Counts[part];
        if (count <= 0)
            continue;
        float const adjusted =
            m_LOD.Tables[part]->AdjustDistance(distance, halfFov, surfaceWidth);
        int pick = -1;
        int index = 0;
        for (index = 0; index < count; ++index)
        {
            if (!(m_LOD.SwitchObject[part][index] < adjusted))
                break;
        }
        if (index < count)
        {
            pick = index;
            if (RtcSlider::IsEnabled("low_character_lod"))
            {
                float const full = m_LOD.Tables[part]->GetSwitchDistance(100.0f);
                if (full < adjusted)
                {
                    if (index + 1 < count)
                        pick = index + 1;
                    else if (part == 0)
                        pick = m_LOD.Counts[0] - 1;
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

// Retail: 0x00445150
void CCharacterObject::DrawOpaque(ICamera* camera)
{
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_CHARACTERS) == 0)
        return;
    if (GetGameOption(GAME_OPT_LIKE_PETAL) != 0)
        return;

    // The hotspot follows the room camera; the body's bounding sphere must touch the room
    // camera's view.
    ICamera* const roomCamera = GetRoomRuntimeCamera(Owner);
    m_Hotspot->UpdateScreenRect(roomCamera);
    float radius = 0.0f;
    Vector center;
    DALib::g_Deform->GetBoundSphere(m_LOD.Instance, &radius, &center);
    if (!MiscUtilSphereInView(roomCamera, &center, radius))
        return;
    if (camera == nullptr)
        return;
    const InstanceIndex instance = GetEngineInstance();
    if (instance == INVALID_INSTANCE_INDEX)
        return;

    PickLods(camera);
    float const frameTime = (float)GetClientFrameTimeCapped();
    DALib::g_Deform->SetLOD(m_LOD.Instance, frameTime, m_LODIDs);

    float const height = GetFloorHeight();
    Owner->DrawShadow((unsigned long)instance, height, 1);
    Owner->LightObject(this);
    // The original leaves the out int uninitialised; here it starts at zero.
    int drawnLOD = 0;
    DALib::g_Deform->Draw(m_LOD.Instance, camera, m_LODIDs, nullptr, &drawnLOD, 0);
}

// Retail: 0x00445280
void CCharacterObject::RestartOwnScript()
{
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
    char const* const idleScript = m_Props.Script;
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

// Retail: 0x00445340
GFScriptSequence* CCharacterObject::CreateOwnScript(char const* scriptName, unsigned char spatial)
{
    if (scriptName == nullptr || scriptName[0] == '\0')
        return nullptr;

    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(Owner, 0);
    if (sequence == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_ObjectDeformableCpp, 0x453,
              "Cannot allocate thorn script\n");
        return sequence;
    }

    // The play frame starts at the identity.
    // Port-only: GFLoadScriptEngine refuses a path outside the data folder; the original loads
    // any path.
    IScriptEngine* const engine = GFLoadScriptEngine(scriptName);
    // Port-only: the original goes on with a null engine and faults in AddScript, or later in
    // GFScript::Advance when the own script plays. Here no own script is made then, as for an
    // empty name.
    if (engine == nullptr)
    {
        g_GFScriptManager.DestroySequence(sequence);
        return nullptr;
    }
    Csys const scriptFrame = ThornScriptGetCsys(engine, nullptr);
    Csys frame;
    frame.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(frame.Orient);

    // On a placement, the placement's frame taken back through the
    // script's own (placementFrame * scriptFrame^-1), and its name.
    char const* placementName = nullptr;
    if (m_Placement != nullptr)
    {
        Csys const placementFrame = m_Placement->Frame;
        placementName = m_Placement->Name;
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
    sequence->SetCallbackContext(nullptr);
    sequence->SetCallbackB(nullptr);
    if (placementName != nullptr)
        sequence->SetName(placementName);
    return sequence;
}

// Retail: 0x00445580
void CCharacterObject::SetOwnScript(char const* scriptName, unsigned char spatial)
{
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

// Retail: 0x00445a60
void CCharacterObject::UpdateHotspotEnabled()
{
    // No behaviour (BehaviorID -1) and no role -> disabled.
    if (m_Props.BehaviorID == 0xffffffff && m_Role == CHARACTER_ROLE_NONE)
    {
        m_Hotspot->Enabled = 0;
        return;
    }
    m_Hotspot->Enabled = 1;
}

// Retail: 0x00445a90
void CCharacterObject::OnHotspotEnter(unsigned long /*cookie*/, int const* /*point*/)
{
    // Not while a window holds the mouse.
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
    unsigned const behaviorID = m_Props.BehaviorID;
    if (behaviorID != 0xffffffff)
    {
        MetaNode<ScriptBehavior>* const node =
            FindBehaviorNode(GetClientLocationRoomScriptBehaviors(Owner->GetRoomID()),
                             behaviorID);
        if (node != nullptr && node->Data != nullptr)
        {
            ScriptBehavior const* const behavior = node->Data;
            if (behavior->GenericScript == 0)
            {
                cursor = "talk_story";
            }
            else
            {
                unsigned const kind = behavior->DialogType;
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

// Retail: 0x00445be0
void CCharacterObject::OnHotspotLeave(unsigned long /*cookie*/, int const* /*point*/)
{
    if (Win3DAnyCaptured())
        return;
    MouseSetCursor("arrow", false);
    m_Hovered = 0;
    NNToolTipHideGlobal();
}

// Retail: 0x00445c10
void CCharacterObject::OnHotspotClick(unsigned long cookie, int const* point)
{
    // Not while a window holds the mouse.
    if (Win3DAnyCaptured())
        return;
    OnHotspotLeave(cookie, point);

    // The character's faction marked met in the visit map (flags | 0x41, the server
    // told) unless bit 0 is already set.
    unsigned const faction = m_Props.FactionID;
    if (faction != 0xffffffff)
    {
        unsigned char flags = 0;
        GetPlayerVisitFlags(faction, &flags, 0, 0);
        if ((flags & 1) == 0)
            SetPlayerVisitFlags(faction, (unsigned char)(flags | 0x41), true);
    }

    // The NavBar may take the click; a character under a script's control does nothing.
    if (CNavBar::BarCharacterClicked(this, m_Role))
        return;
    if (m_ScriptState != CHARACTER_SCRIPT_OWN)
        return;

    // With a behaviour, its script (the dealer opened when it stops) and the server told
    // (GFObjSelect).
    if (m_Props.BehaviorID != 0xffffffff)
    {
        StartCharacterBehaviorScript(this, Owner, m_Placement, m_Props.BehaviorID,
                                     &OnBehaviorScriptStopped, this);
        GetLocalServerInterface()->GFObjSelect(m_Props.GetKey(),
                                               GetPlayerConnectionID());
        return;
    }
    OpenRoleDealer(m_Role);
}

// Retail: 0x004454e0
void CCharacterObject::TakeOverForScript(unsigned char keepOwnScript)
{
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
    NoUpdate = 1;
}

// Retail: 0x00445540
void CCharacterObject::ResetScriptState(unsigned char release)
{
    // NoUpdate is written before the branch.
    NoUpdate = 0;
    if (release == 0)
    {
        m_ScriptState = CHARACTER_SCRIPT_RELEASED;
        return;
    }
    m_OwnScript = nullptr;
    m_OwnScriptPlaying = 0;
    MallocStrfree(&m_OwnScriptName);
}

// Retail: 0x00445620
long CCharacterObject::FindPart(char const* partName)
{
    // With no unused entry the hit goes to entry 0. The name is replaced with CRT free /
    // _strdup, not the MallocStrcpy / MallocStrfree pair.
    int unused = -1;
    int index = 0;
    for (; index < PART_CACHE_ENTRIES; ++index)
    {
        PartCacheEntry const& entry = m_Parts[index];
        if (entry.Used != 0 && entry.Name != nullptr && _stricmp(entry.Name, partName) == 0 &&
            entry.Part != -1)
            return entry.Part;
        if (unused < 0 && entry.Used == 0)
            unused = index;
    }
    if (unused < 0)
        unused = 0;

    long const part = CompoundInstanceFindFirstName(
        GetEngineInstance(), partName);
    if (part != -1)
    {
        PartCacheEntry& entry = m_Parts[unused];
        entry.Part = part;
        if (entry.Name != nullptr)
        {
            std::free(entry.Name);
            entry.Name = nullptr;
        }
        entry.Name = _strdup(partName);
        entry.Used = 1;
    }
    return part;
}

// Retail: 0x004456e0
void CCharacterObject::AddMotionHandle(int handle)
{
    if (handle != -1)
        ++m_ActiveMotions;
}

// Retail: 0x004456f0
void CCharacterObject::RemoveMotionHandle(int handle)
{
    if (handle != -1)
        --m_ActiveMotions;
}

// Retail: 0x00445700
void CCharacterObject::AddAimHandle(void* handle)
{
    if (reinterpret_cast<intptr_t>(handle) != -1)
        ++m_ActiveAims;
}

// Retail: 0x00445710
void CCharacterObject::RemoveAimHandle(void* handle)
{
    if (reinterpret_cast<intptr_t>(handle) != -1)
        --m_ActiveAims;
}

void CCharacterObject::ReplaceProps(CharacterProperties const& props)
{
    m_Props.Destroy();
    m_Props = props;
}

// Retail: 0x00445720
char const* CCharacterObject::ResolveBgcsContextToken(char const* templateName) const
{
    // Every exit returns g_BgcsContextBuffer.

    int const gender = GetCostumeDescriptions()->GetCostumeGender(m_Props.Cost);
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

    unsigned const baseID = Owner->GetBaseID();

    if (_stricmp(templateName, "$BGCS_Base_Name") == 0)
    {
        // A trailing "_base" is dropped when the whole buffer is longer.
        strcat(g_BgcsContextBuffer, "W02aF_");
        strcat(g_BgcsContextBuffer, Universe::GetBase(baseID)->Nickname.Value);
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
        // An empty BGCS_base_run_by is reported with a second GetBase for the nickname.
        char const* const runBy = Universe::GetBase(baseID)->GetBgcsBaseRunBy();
        strcat(g_BgcsContextBuffer, runBy);
        if (runBy[0] != '\0')
            return g_BgcsContextBuffer;
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: No BGCS_base_run_by specified for base %s, cannot resolve "
              "voice profile message %s\n",
              g_ObjectDeformableCpp, 0x54a, Universe::GetBase(baseID)->Nickname.Value, templateName);
        return g_BgcsContextBuffer;
    }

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

    // The faction nickname.
    strcat(g_BgcsContextBuffer, prefix);
    FixedString<16> nickname;
    nickname.Length = 0;
    nickname.Data[0] = '\0';
    Reputation::GetNickname(nickname, m_Props.FactionID);
    strcat(g_BgcsContextBuffer, nickname.Data);
    return g_BgcsContextBuffer;
}

// ============================================================================================
// Free functions
// ============================================================================================

// Retail: 0x00443e90
void ReleaseSharedCharacterLOD()
{
    if (g_SharedCharacterLOD.Instance != nullptr)
        DALib::g_Deform->Destroy(g_SharedCharacterLOD.Instance);
    g_SharedCharacterLOD.Instance = nullptr;
    int index = 0;
    for (index = 0; index < 4; ++index)
    {
        g_SharedCharacterLOD.Counts[index] = 0;
        g_SharedCharacterLOD.Tables[index] = nullptr;
    }
}

// Retail: 0x00435b80
CCharacterObject* CreateCharacterObject(CharacterProperties const& props, CharPlaceInfo* placement,
                                        int placementIndex, CRoomRuntime* owner,
                                        unsigned char scriptSpatial, Csys const& frame)
{
    CharacterDesc desc;
    desc.Props = props;
    desc.Placement = placement;
    desc.PlacementIndex = placementIndex;
    desc.ScriptSpatial = scriptSpatial;
    desc.Pos = frame.Pos;
    desc.Orient = frame.Orient;
    // A failed allocation gives null.
    CCharacterObject* const character = new (std::nothrow) CCharacterObject(owner, desc);
    return character;
}

// Retail: 0x00435dd0
void StartCharacterBehaviorScript(CCharacterObject* character, CRoomRuntime* room,
                                  CharPlaceInfo const* placement, unsigned behaviorKey,
                                  void(__cdecl* callback)(void*, void*, unsigned char),
                                  void* callbackA)
{
    unsigned const roomID = (room != nullptr) ? room->GetRoomID() : 0;
    char const* const placementName = (placement != nullptr) ? placement->Name : nullptr;
    MetaNode<ScriptBehavior>* const node =
        FindBehaviorNode(GetClientLocationRoomScriptBehaviors(roomID), behaviorKey);
    if (node == nullptr)
        return;
    ScriptBehavior const* const behavior = node->Data;
    if (behavior == nullptr)
        return;

    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(room, 0);
    if (sequence == nullptr)
        return;

    // Each of the behaviour's scripts with a file, at the identity.
    Csys frame;
    frame.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(frame.Orient);
    int index = 0;
    for (index = 0; index < behavior->ScriptCount; ++index)
    {
        char const* const file = behavior->ScriptFiles[index];
        if (file == nullptr || file[0] == '\0')
            continue;
        sequence->AddScript(file, (int)behavior->ScriptKinds[index], &frame,
                            nullptr);
    }

    sequence->SetDialog((int)behavior->DialogType, (int)behavior->OfferID,
                        (int)behavior->OfferKind, behavior->NameFmtStr,
                        behavior->DescFmtStr);

    // BindSingleCharacter set -- this character alone, bound as the mirror's first;
    // clear -- the listed characters by key under their names, bound by name.
    int bindMode = 0;
    if (behavior->BindSingleCharacter != 0)
    {
        sequence->AddMirror(character, nullptr);
        bindMode = 1;
    }
    else
    {
        bindMode = 2;
        for (index = 0; index < behavior->IDArrayCount; ++index)
        {
            char const* const name = behavior->StringArray[index];
            CCharacterObject* const listed =
                room->FindCharacterByKey(behavior->IDArray[index]);
            sequence->AddMirror(listed, name);
        }
    }

    // A dealer role's script (trader, ship dealer, equipment dealer) counts as a transition.
    sequence->SetBindMode(bindMode);
    sequence->SetLetterbox(1);
    sequence->SetApplySpatial(behavior->ApplySpatial);
    sequence->SetName(placementName);
    sequence->SetPriority(0);
    sequence->SetCallback(callback);
    sequence->SetCallbackB(nullptr);
    sequence->SetDuckAmbient(1);
    sequence->SetDuckMusic(1);
    sequence->SetCallbackContext(callbackA);
    sequence->SetLocation(behavior->RelocateLocationID);
    sequence->SetSkippable(behavior->GenericScript);
    sequence->SetRTCID(behavior->RTCID);
    int const role = character->GetRole();
    sequence->SetTransition((role == CHARACTER_ROLE_TRADER || role == CHARACTER_ROLE_SHIP_DEALER ||
                             role == CHARACTER_ROLE_EQUIPMENT_DEALER)
                                ? 1
                                : 0);
    sequence->Play();
}

// Retail: 0x00435cf0
void PlacePlayerAtSetpoint(char const* setpointName)
{
    // The room runtime and the RoomData are not null-tested, as in the original.
    CRoomRuntime* const runtime = GetClientCurrentLocationRuntime();
    RoomData* const room = LookupClientLocationRoom(GetClientLocationCurrentRoom());

    // The setpoint vector's size is re-read every pass.
    SetpointInfo const* found = nullptr;
    size_t index = 0;
    for (index = 0; index < room->Setpoints.size(); ++index)
    {
        SetpointInfo const* const setpoint = room->Setpoints[index];
        if (_stricmp(setpoint->Name, setpointName) == 0) // DACOM stricmp
        {
            found = setpoint;
            break;
        }
    }
    if (found == nullptr)
        return;

    Vector pos = found->Frame.Pos;
    Matrix orient = found->Frame.Orient;

    CCharacterObject* const player = runtime->PlayerCharacter();
    if (player == nullptr)
        return;
    void* const instance = player->GetLOD().Instance;
    DALib::g_Deform->SetPosePos(instance, &pos);
    DALib::g_Deform->SetPoseOri(instance, &orient);
    player->SetFloorHeight(pos.y);
}
