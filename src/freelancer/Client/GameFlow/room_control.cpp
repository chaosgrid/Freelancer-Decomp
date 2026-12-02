// RoomControl: the runtime of a base room. Loads the room's props, characters, flashlights and
// ship pads, steps the camera moves and buttons every frame, and draws the room. Declared in
// room_control.h.
//
// Retail: freelancer.exe, Client\gf\RoomControl.cpp.

#include "GameFlow/room_control.h"
#include "bit_cast.h"

#include "alchemy.h"
#include "GameFlow/anim_script_set.h"
#include "Core/player_state.h" // GetPlayerShipArchetypeIDRetail / GetPlayerEquipDescListRetail
#include "NeuroNet/Economy/client_base_market.h"     // ClientMarket, GetClientLocationBaseMarket (FUN_0043a510)
#include "Common/Graphics/fade_to_black.h"          // SetFadeImmediate (FUN_00412070), SetFadeTarget (FUN_00412050)
#include "Space/Effects/flash_light.h"
#include "GameFlow/gameflow.h"               // HoldGameflowTime / ClearHoveredHotspot / UnlockHotspotInput
#include "Common/mouse.h"          // MouseSetCursor (FUN_0041dde0), SetClientMouseCursorDrawFlag
#include "Space/space_letterbox.h"        // SetLetterboxTarget (FUN_0041a0f0)
#include "GameFlow/object_prop.h"
#include "Core/game_options.h"
#include "Space/player_spawn.h"       // GetPlayerConnectionID (DAT_00673344)
#include "Network/server_connect.h"     // GetLocalServerInterface (DAT_0067ecd0)
#include "GameFlow/Thorn/gf_thorn_light.h"
#include "GameFlow/Thorn/gf_thorn_scene.h"
#include "GameFlow/gf_character_object.h"
#include "GameFlow/gf_object_ship.h"
#include "GameFlow/Thorn/gf_script.h"
#include "GameFlow/location_controller.h"
#include "GameFlow/mirror_property_bucket.h"
#include "NeuroNet/nn_main_button.h"     // g_NNKeepPanelOpen (DAT_0066d359)
#include "GameFlow/room_camera.h"
#include "GameFlow/room_control_hotspot.h" // RoomButton family (Client\Gf\RoomControlHotspot.cpp)
#include "Common/client_cliobj.h"
#include "Common/Graphics/engine_light.h"
#include "Core/perf_options.h"
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_render.h"

#include "DALib.h"
#include "common_archetype.h"   // Archetype::GetShip
#include "common_csys.h"
#include "x86math.h"            // CI3DMathEngine (the room camera move's quaternions)
#include "common_goods.h"
#include "common_id.h"          // MakeLocationID (FUN_0043a4f0's callee)
#include "common_iface.h"
#include "common_misc.h"
#include "common_newchar.h"
#include "server_pub.h"      // IServer
#include "dacom.h"
#include "engine/engbase.h"
#include "render/IFLAppearance.h"
#include "render/IRenderPipeline.h"
#include "render/rendcomp.h"
#include "render/shading.h"

#include <list>
#include <math.h>
#include <new>
#include <set>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

namespace
{
    // .rdata 0x005cbf24 -- the source path RoomControl.cpp hands FDUMP and FUN_00422610.
    char const g_RoomControlCpp[] = "E:\\FL\\Scratch\\Source\\Client\\gf\\RoomControl.cpp";

    // Inlined in FUN_004496b0: FUN_00447bb0 packs RoomData's camera frame (+0x1d8 orientation,
    // +0x1cc position) into one transform for FUN_00556cd0, then FUN_00556ce0 / 556e00 / 556f10
    // take +0x1fc / +0x200 / +0x204 as they are.
    void InstallRoomDataCamera(CRoomCamera* camera, RoomCameraInfo const& info)
    {
        float transform[12];
        memcpy(transform, &info.m_Frame.m_Orient, sizeof(float) * 9);
        memcpy(transform + 9, &info.m_Frame.m_Pos, sizeof(float) * 3);
        RoomCameraSetTransform(camera, transform);
        RoomCameraSetHalfFovX(camera, info.m_Fov);
        RoomCameraSetZNear(camera, info.m_NearPlane);
        RoomCameraSetZFar(camera, info.m_FarPlane);
    }

}

static_assert(offsetof(CRoomObject, m_NoUpdate) == 0x04, "RoomObject +0x04");
static_assert(offsetof(CRoomObject, m_Owner) == 0x08, "RoomObject owner +0x08");
static_assert(offsetof(CRoomObject, m_AmbientSource) == 0x0C, "RoomObject +0x0c");
static_assert(offsetof(CRoomObject, m_Visible) == 0x10, "RoomObject +0x10");
static_assert(offsetof(CRoomObject, m_Layer) == 0x16, "RoomObject layer +0x16");
static_assert(offsetof(CRoomObject, m_RenderMode) == 0x18, "RoomObject +0x18");
static_assert(offsetof(CRoomObject, m_FloorHeight) == 0x1C, "RoomObject +0x1c");
static_assert(offsetof(CRoomObject, m_MaterialEntries) == 0x20, "RoomObject vector +0x20");

// The offsets below are retail's. They hold when std::vector is 0x10 bytes (the iterator-debug
// builds, like retail's VC6 vector with its allocator byte); a release build's 0x0c-byte vector
// shifts everything past +0x2c by four, which nothing in the port reads by raw offset.
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
static_assert(sizeof(CRoomObject) == 0x30, "RoomObject sizeof 0x30");
static_assert(offsetof(CRoomRuntime, m_BaseID) == 0x34, "CRoomRuntime +0x34");
static_assert(offsetof(CRoomRuntime, m_MainInstance) == 0x44, "CRoomRuntime +0x44");
static_assert(offsetof(CRoomRuntime, m_MainScript) == 0x48, "CRoomRuntime +0x48");
static_assert(offsetof(CRoomRuntime, m_Scripts) == 0x4C, "CRoomRuntime +0x4C");
static_assert(offsetof(CRoomRuntime, m_Handles64) == 0x64, "CRoomRuntime +0x64");
static_assert(offsetof(CRoomRuntime, m_Room) == 0x40, "CRoomRuntime +0x40");
static_assert(offsetof(CRoomRuntime, m_RoomLights) == 0xE4, "CRoomRuntime +0xE4");
static_assert(offsetof(CRoomRuntime, m_RoomLightCount) == 0x2E4, "CRoomRuntime +0x2E4");
static_assert(offsetof(CRoomRuntime, m_FrameLights) == 0x2E8, "CRoomRuntime +0x2E8");
static_assert(offsetof(CRoomRuntime, m_FrameLightCount) == 0x4E8, "CRoomRuntime +0x4E8");
static_assert(offsetof(CRoomRuntime, m_FrameAmbient) == 0x4EC, "CRoomRuntime +0x4EC");
static_assert(offsetof(CRoomRuntime, m_SingleLightIndex) == 0x4F8, "CRoomRuntime +0x4F8");
static_assert(offsetof(CRoomRuntime, m_SingleLight) == 0x4FC, "CRoomRuntime +0x4FC");
static_assert(offsetof(CRoomRuntime, m_Camera) == 0x500, "CRoomRuntime Camera +0x500");
static_assert(offsetof(CRoomRuntime, m_Placements) == 0x504, "CRoomRuntime +0x504");
static_assert(offsetof(CRoomRuntime, m_SceneFlags) == 0x514, "CRoomRuntime +0x514");
static_assert(offsetof(CRoomRuntime, m_Characters) == 0x518, "CRoomRuntime +0x518");
static_assert(offsetof(CRoomRuntime, m_Props) == 0x618, "CRoomRuntime +0x618");
static_assert(offsetof(CRoomRuntime, m_PropCount) == 0x818, "CRoomRuntime +0x818");
static_assert(offsetof(CRoomRuntime, m_Flashlights) == 0x81C, "CRoomRuntime +0x81C");
static_assert(offsetof(CRoomRuntime, m_FlashlightCount) == 0x101C, "CRoomRuntime +0x101C");
static_assert(offsetof(CRoomRuntime, m_ShipPads) == 0x1020, "CRoomRuntime +0x1020");
static_assert(offsetof(CRoomRuntime, m_SceneAmbient) == 0x1038, "CRoomRuntime +0x1038");
static_assert(offsetof(CRoomRuntime, m_SceneTraffic) == 0x108C, "CRoomRuntime +0x108C");
static_assert(offsetof(CRoomRuntime, m_SceneOnce) == 0x10E0, "CRoomRuntime +0x10E0");
static_assert(offsetof(CRoomRuntime, m_SceneOnceCount) == 0x1130, "CRoomRuntime +0x1130");
static_assert(offsetof(CRoomRuntime, m_ControllerCount) == 0x1334, "CRoomRuntime +0x1334");
static_assert(offsetof(CRoomRuntime, m_CameraMoving) == 0x1338, "CRoomRuntime +0x1338");
static_assert(offsetof(CRoomRuntime, m_CameraMoveSkippable) == 0x1340, "CRoomRuntime +0x1340");
static_assert(offsetof(CRoomRuntime, m_CameraToQuat) == 0x1348, "CRoomRuntime +0x1348");
static_assert(offsetof(CRoomRuntime, m_CameraFromQuat) == 0x1370, "CRoomRuntime +0x1370");
static_assert(offsetof(CRoomRuntime, m_CameraDone) == 0x1398, "CRoomRuntime +0x1398");
static_assert(offsetof(CRoomRuntime, m_TrackCameraIndex) == 0x13a4, "CRoomRuntime +0x13a4");
static_assert(sizeof(CRoomRuntime) == 0x13AC, "CRoomRuntime sizeof 0x13AC");
#endif

// DAT_00679a10 (list head DAT_00679a14, size DAT_00679a18) -- every RoomObject, in
// construction order.
namespace
{
    std::list<CRoomObject*> g_RoomObjects;
}

std::list<CRoomObject*>& GetRoomObjectList()
{
    // FUN_005593c0.
    return g_RoomObjects;
}

CRoomObject::CRoomObject(CRoomRuntime* inOwner)
    : m_NoUpdate(0),
      m_Owner(inOwner),
      m_AmbientSource(nullptr),
      m_Visible(1),
      m_Lit(1),
      m_Fog(1),
      m_EnvMap(0),
      m_RunningLights(0),
      m_LightGroup(0),
      m_Layer(0),
      m_RenderMode(ROOM_RENDER_MESH),
      m_FloorHeight(0.0f),
      m_MaterialEntries()
{
    // FUN_005593d0 (the vector's allocator byte at +0x20 takes the argument's low byte, which
    // only VC6's allocator stored); then appended to DAT_00679a10.
    g_RoomObjects.push_back(this);
}

CRoomObject::~CRoomObject()
{
    // FUN_005594b0. The size is re-read each pass.
    size_t index = 0;
    for (index = 0; index < m_MaterialEntries.size(); ++index)
        Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntries[index]);
    m_MaterialEntries.clear();

    std::list<CRoomObject*>::iterator it = g_RoomObjects.begin();
    for (; it != g_RoomObjects.end(); ++it)
    {
        if (*it == this)
        {
            g_RoomObjects.erase(it);
            break;
        }
    }
}

bool CRoomObject::Slot1()
{
    // FUN_0044fd00.
    return false;
}

bool CRoomObject::IsVisible()
{
    // LAB_00444050.
    return m_Visible != 0;
}

void CRoomObject::SetFloorHeight(float value)
{
    // LAB_00443850.
    m_FloorHeight = value;
}

float CRoomObject::GetFloorHeight()
{
    // LAB_00443860.
    return m_FloorHeight;
}

InstanceIndex CRoomObject::GetEngineInstance()
{
    // FUN_00450870.
    return ROOM_OBJECT_NO_INSTANCE;
}

void CRoomObject::DrawOpaque(ICamera* /*Camera*/)
{
    // 0x0053e4a0 (ICF-folded empty body, IDPMsgHandler::OnAddHost).
}

void CRoomObject::DrawTranslucent(ICamera* /*Camera*/)
{
    // 0x0053e4a0.
}

void CRoomObject::DrawEffects(ICamera* /*Camera*/)
{
    // 0x0053e4a0.
}

void CRoomObject::OnHotspotEnter(unsigned long /*Cookie*/, int const* /*Point*/)
{
    // 0x0053aaa0 (ICF-folded empty body, IDPMsgHandler::OnReceive).
}

void CRoomObject::OnHotspotLeave(unsigned long /*Cookie*/, int const* /*Point*/)
{
    // 0x0053aaa0.
}

void CRoomObject::OnHotspotClick(unsigned long /*Cookie*/, int const* /*Point*/)
{
    // 0x0053aaa0.
}

// ---------------------------------------------------------------------------
// The character placements (+0x504) and the characters (+0x518).
// ---------------------------------------------------------------------------

// FUN_004356d0 (thiscall on the vector, RET 4) -- the room's placements whose posture is not 3
// (special), counted, the vector grown to hold them, then each appended {placement, null}.
static void BuildCharacterPlacements(std::vector<RoomCharPlacement>& placements,
                                     std::vector<CharPlaceInfo*> const& source)
{
    int wanted = 0;
    int index = 0;
    for (index = 0; index < (int)source.size(); ++index)
    {
        if (source[index]->m_Posture != SETPOINT_POSTURE_SPECIAL)
            ++wanted;
    }
    // Retail reallocates to exactly that many.
    if (placements.capacity() < (size_t)wanted)
        placements.reserve((size_t)wanted);
    // The grow paths FUN_004363b0 / FUN_00436bb0 are vector::insert's.
    for (index = 0; index < (int)source.size(); ++index)
    {
        CharPlaceInfo* const info = source[index];
        if (info->m_Posture == SETPOINT_POSTURE_SPECIAL)
            continue;
        RoomCharPlacement placement;
        placement.info = info;
        placement.character = nullptr;
        placements.push_back(placement);
    }
}

// FUN_00435b40 (cdecl) -- a costume worth drawing: any of the four part ids, or accessories.
static bool CostumeHasParts(Costume const& cost)
{
    bool has = false;
    if (cost.m_PartIDs[0] != 0)
        has = true;
    if (cost.m_PartIDs[1] != 0)
        has = true;
    if (cost.m_PartIDs[2] != 0)
        has = true;
    if (cost.m_PartIDs[3] != 0)
        has = true;
    if ((int)cost.m_AccessoryCount > 0)
        has = true;
    return has;
}

// FUN_00435960 (thiscall on the vector, RET 8) -- a character for Props on a free placement:
// the one named by the record (+0x18), else for a pc / rpc record (a foreign session makes it
// rpc, 2) the first of that char type (+0x34) and posture (+0x38 == record +0x20); a free
// placement found -> FUN_00435b80 with it (scriptSpatial 0), stored in the element. A record
// of another kind gets a character with no placement (FUN_00435a5c: index -1, identity frame,
// scriptSpatial 1). No placement found -> null.
static CCharacterObject* CreatePlacedCharacter(std::vector<RoomCharPlacement>& placements,
                                               CharacterProperties const& props,
                                               CRoomRuntime* room)
{
    int charType = (int)props.m_CharType;
    if (props.m_SessionID != 0 && props.m_SessionID != GetPlayerConnectionID())
        charType = SETPOINT_CHAR_RPC;

    int found = -1;
    int index = 0;
    if (props.m_NameAnsi != nullptr && props.m_NameAnsi[0] != '\0')
    {
        for (index = 0; index < (int)placements.size(); ++index)
        {
            if (placements[index].character != nullptr)
                continue;
            if (placements[index].info->IsNamed(props.m_NameAnsi))
            {
                found = index;
                break;
            }
        }
    }
    else if (charType == SETPOINT_CHAR_PC || charType == SETPOINT_CHAR_RPC)
    {
        for (index = 0; index < (int)placements.size(); ++index)
        {
            if (placements[index].character != nullptr)
                continue;
            CharPlaceInfo const* const info = placements[index].info;
            if (charType == info->m_CharType && (int)props.m_Posture == info->m_Posture)
            {
                found = index;
                break;
            }
        }
    }
    else
    {
        // FUN_00435a5c (a tail jump): no placement, the identity frame.
        Csys frame;
        frame.m_Pos = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(frame.m_Orient);
        return CreateCharacterObject(props, nullptr, -1, room, 1, frame);
    }

    // The -1 test is retail's own.
    if (found == -1)
        return nullptr;
    CharPlaceInfo* const info = placements[found].info;
    Csys const frame = info->m_Frame;
    CCharacterObject* const character = CreateCharacterObject(props, info, found, room, 0, frame);
    placements[found].character = character;
    return character;
}

// FUN_00449e10 (thiscall, RET 4) -- character Slot deleted: its placement freed
// (FUN_00435b20 on +0x504), the object through its deleting destructor, the slot cleared.

// FUN_0044ceb0 (thiscall) -- the +0x1134 buttons, +0x1334 and +0x13a8 zeroed. Caller: the ctor
// FUN_00449260.
void CRoomRuntime::ClearButtons()
{
    int index = 0;
    for (index = 0; index < 0x80; ++index)
        m_Controllers[index] = nullptr;
    m_ControllerCount = 0;
    Field_0x13a8 = 0;
}

// FUN_0044d1c0 (thiscall) -- every non-null +0x1134 button deleted (slot 0 with 1) and its slot
// cleared; the count (+0x1334, re-read each pass) is left as it is. Caller: the dtor
// FUN_00449420.
void CRoomRuntime::DeleteButtons()
{
    int index = 0;
    for (index = 0; index < m_ControllerCount; ++index)
    {
        if (m_Controllers[index] != nullptr)
        {
            delete m_Controllers[index];
            m_Controllers[index] = nullptr;
        }
    }
}

CRoomRuntime::CRoomRuntime()
    : CRoomObject(nullptr)
{
    // FUN_00449260. The RoomObject base with a null owner; FUN_00555a40 / FUN_0059ec40 (the
    // Placements member) / FUN_004488d0.
    m_Scripts.Init();
    m_ShipPads.Init();

    // +0x44 / +0x48 are not written here; the zero-filled block CreateRoomRuntime hands in leaves
    // them 0 until FUN_004496b0 sets -1.
    m_BaseID = 0;
    m_RoomID = 0;
    m_LocationBase = nullptr;
    m_Room = nullptr;

    unsigned index = 0;
    for (index = 0; index < 0x20; ++index)
        m_Handles64[index] = 0xffffffff;

    m_RoomLightCount = 0;
    for (index = 0; index < 0x80; ++index)
        m_RoomLights[index] = nullptr;
    m_FrameLightCount = 0;
    for (index = 0; index < 0x80; ++index)
        m_FrameLights[index] = nullptr;

    m_FrameAmbient.r = 0.0f;
    m_FrameAmbient.g = 0.0f;
    m_FrameAmbient.b = 0.0f;
    GFFogReset(); // FUN_004546d0

    m_SingleLightIndex = 0;
    m_SingleLight = 0;
    m_Camera = nullptr;
    m_SceneFlags[ROOM_START_SCRIPT_CHECKED] = 0;
    m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = 0;
    m_SceneFlags[ROOM_START_SCRIPT_REQUESTED] = 0;
    m_SceneFlags[ROOM_START_SCRIPT_RAN] = 0;
    for (index = 0; index < 0x40; ++index)
        m_Characters[index] = nullptr;
    m_PropCount = 0;
    for (index = 0; index < 0x80; ++index)
        m_Props[index] = nullptr;
    for (index = 0; index < 0x200; ++index)
        m_Flashlights[index] = nullptr;
    m_FlashlightCount = 0;

    ClearButtons(); // FUN_0044ceb0

    // One index of each array per pass, as retail.
    for (index = 0; index < 0x10; ++index)
    {
        m_SceneAmbient[index] = nullptr;
        m_SceneTraffic[index] = nullptr;
        m_SceneOnce[index] = nullptr;
        m_SceneAmbientFlag[index] = 1;
        m_SceneTrafficFlag[index] = 1;
        m_SceneOnceFlag[index] = 1;
    }
    m_SceneAmbientCount = 0;
    m_SceneTrafficCount = 0;
    m_SceneOnceCount = 0;
    m_CameraMoving = 0;
    m_TrackCameraIndex = 0;
    m_CameraMoveSkippable = 0;
}

CRoomRuntime::~CRoomRuntime()
{
    // FUN_00449420. Every script sequence of any room is deleted (FUN_00456930). The scene
    // counts are re-read each pass and never written.
    g_GFScriptManager.DestroyAll();
    int sceneIndex = 0;
    for (sceneIndex = 0; sceneIndex < m_SceneAmbientCount; ++sceneIndex)
        MallocStrfree(&m_SceneAmbient[sceneIndex]);
    for (sceneIndex = 0; sceneIndex < m_SceneTrafficCount; ++sceneIndex)
        MallocStrfree(&m_SceneTraffic[sceneIndex]);
    for (sceneIndex = 0; sceneIndex < m_SceneOnceCount; ++sceneIndex)
        MallocStrfree(&m_SceneOnce[sceneIndex]);

    DeleteButtons(); // FUN_0044d1c0

    // Only with RoomData+0x1a4 (the FlashLightSet records) not empty.
    if (!m_Room->m_FlashLightSets.empty())
    {
        int flashIndex = 0;
        for (flashIndex = 0; flashIndex < m_FlashlightCount; ++flashIndex)
        {
            if (m_Flashlights[flashIndex] != nullptr)
                delete m_Flashlights[flashIndex];
            m_Flashlights[flashIndex] = nullptr;
        }
        m_FlashlightCount = 0;
    }

    // Deleting the room's main prop first sets +0x58 (the script table's +0x0c) and +0x48 to -1, because the
    // prop's own destructor closes that script.
    int propIndex = 0;
    for (propIndex = 0; propIndex < m_PropCount; ++propIndex)
    {
        if (m_Props[propIndex]->m_RoomMain == 1)
        {
            m_Scripts.m_Script = 0xffffffff;
            m_MainScript = 0xffffffff;
        }
        if (m_Props[propIndex] != nullptr)
            delete m_Props[propIndex];
        m_Props[propIndex] = nullptr;
    }
    m_PropCount = 0;

    int characterSlot = 0;
    for (characterSlot = 0; characterSlot < 0x40; ++characterSlot)
        DeleteCharacter(characterSlot);

    RoomCameraDestroy(m_Camera);
    m_Camera = nullptr;
    int lightIndex = 0;
    for (lightIndex = 0; lightIndex < m_RoomLightCount; ++lightIndex)
        GFLightWrapperDestroy(&m_RoomLights[lightIndex]);
    m_RoomLightCount = 0;
    m_FrameLightCount = 0;

    int animIndex = 0;
    for (animIndex = 0; animIndex < m_Room->m_AnimationCount; ++animIndex)
        AnimScriptSetStopPlayback(&m_Handles64[animIndex]); // FUN_00555ca0

    m_Scripts.Destroy();
    m_MainInstance = ROOM_OBJECT_NO_INSTANCE;
    m_MainScript = 0xffffffff;
    m_Room->Unfixup();

    SetFadeImmediate(1.0f); // FUN_00412070

    // Then, as retail: the m_ShipPads member's destructor FUN_004488f0 first, the Placements
    // member's FUN_004de730, the +0x4c member's FUN_00555a90 (a second pass over the emptied
    // table), ~CEventHandler FUN_00576010, and ~CRoomObject FUN_005594b0.
}

// FUN_0044a030 (thiscall, no arguments) -- one Gf::ObjectProp per RoomData+0x158 record whose
// priority the RtcSlider enables, its RoomObject flags copied from the record; the record
// marked as the room's main prop hands its engine instance and main script to +0x44 / +0x48.
void CRoomRuntime::LoadProps()
{
    m_PropCount = 0;
    unsigned index = 0;
    for (index = 0; index < m_Room->m_Props.size(); ++index)
    {
        RoomPropInfo const* record = m_Room->m_Props[index];
        if (!RtcSlider::IsEnabled((unsigned long)record->m_PriorityID))
            continue;

        PropData data;
        data.templateObject = record->m_Template;
        data.name = record->m_Name;
        data.type = record->m_Category;
        data.pos = record->m_Frame.m_Pos;
        data.orient = record->m_Frame.m_Orient;
        data.loadout = record->m_Loadout;

        CObjectProp* prop = new CObjectProp(this, data); // operator new(0x80)
        m_Props[m_PropCount] = prop;
        prop->m_Visible = record->m_Visible ? 1 : 0;
        prop->m_Lit = record->m_Lit ? 1 : 0;
        prop->m_Fog = record->m_Fog ? 1 : 0;
        prop->m_RoomMain = record->m_RoomMain ? 1 : 0;
        prop->m_LightGroup = record->m_LightGroup;
        prop->m_Layer = record->m_Layer;
        prop->m_RenderMode = (int)record->m_RenderType;
        prop->m_RunningLights = record->m_RunningLights ? 1 : 0;
        if (record->m_RoomMain)
        {
            m_MainInstance = prop->GetEngineInstance();
            m_MainScript = prop->GetMainScript();
        }
        ++m_PropCount;
    }
}

CObjectProp* CRoomRuntime::FindProp(char const* name)
{
    // FUN_0044a2f0: the first prop whose +0x38 name (null -> "") equals Name byte for byte.
    int index = 0;
    for (index = 0; index < m_PropCount; ++index)
    {
        if (strcmp(m_Props[index]->GetName(), name) == 0)
            return m_Props[index];
    }
    return nullptr;
}

void CRoomRuntime::AddProp(CObjectProp* prop)
{
    // FUN_0044a380: no bound check.
    m_Props[m_PropCount] = prop;
    ++m_PropCount;
}

unsigned GetRoomRuntimeBaseID(CRoomRuntime* runtime)
{
    // +0x34, read directly by FUN_00446280 through the prop's owner.
    return runtime->m_BaseID;
}

RoomData* GetRoomRuntimeRoomData(CRoomRuntime* runtime)
{
    // +0x40, read directly by the Gf script spawn (Script+0x30 -> +0x40).
    return runtime->m_Room;
}

unsigned char CRoomRuntime::IsCameraMoving()
{
    // FUN_0044c4a0.
    return m_CameraMoving;
}

void CRoomRuntime::ClearCameraMoving()
{
    // FUN_0044c490. g_NNKeepPanelOpen is DAT_0066d359.
    m_CameraMoving = 0;
    g_NNKeepPanelOpen = 0;
}

void RoomControlSetCameraMoveSkippable(CRoomRuntime* runtime, unsigned char value)
{
    // Inlined in the NavBar.
    runtime->m_CameraMoveSkippable = value;
}

void CRoomRuntime::NotifyControllers(int /*A*/, int b, int c)
{
    // FUN_0044d240.
    if (c == -1)
        return;
    if (b != 3)
        return;
    // The count is re-read each pass and the entries are not null-tested.
    int index = 0;
    for (index = 0; index < m_ControllerCount; ++index)
    {
        CRoomButton* const button = m_Controllers[index];
        if ((int)button->m_Location == c || button->m_Behavior == c)
            button->Activate();
    }
}

namespace
{
    // DAT_00668ac0 -- the room camera move's lazily acquired 3DMathEngine (FUN_005b73e0 on
    // first use, at every use site).
    CI3DMathEngine* g_RoomCameraMath = nullptr;

    CI3DMathEngine* RoomCameraMath()
    {
        if (g_RoomCameraMath == nullptr)
            g_RoomCameraMath = Acquire3DMathEngine();
        return g_RoomCameraMath;
    }

    // The RoomData +0x138 camera named CameraName (DACOM stricmp(CameraName, info +0x00), the
    // count (+0x13c - +0x138) / 4, 0 for a null vector), or null -- the loop FUN_0044c290 and
    // FUN_0044ba60 both inline.
    RoomCameraInfo const* FindRoomDataCamera(CRoomRuntime* runtime, char const* cameraName)
    {
        std::vector<RoomCameraInfo*> const& cameras = runtime->m_Room->m_Cameras;
        int const count = (int)cameras.size();
        int index = 0;
        for (index = 0; index < count; ++index)
        {
            RoomCameraInfo const* const info = cameras[index];
            if (_stricmp(cameraName, info->m_Name) == 0)
                return info;
        }
        return nullptr;
    }

    // The part FUN_0044c290 and FUN_0044ba60 share: the destination from the RoomData camera (orientation as a quaternion through
    // slot 0x50, position +0x04, half fov / near / far +0x34 / +0x38 / +0x3c) and the start
    // from the +0x500 camera (slot 4 orientation -> slot 0x50, slot 3 position, slots 6 / 8 / 9).
    // The start's far plane is returned; FUN_0044c290 stores it at +0x1394 at once, FUN_0044ba60
    // after the callback's three arguments are read.
    float SetCameraMoveEnds(CRoomRuntime* runtime, RoomCameraInfo const* info)
    {
        RoomCameraMath()->MatrixToQuaternion(runtime->m_CameraToQuat,
                                             info->m_Frame.m_Orient);
        runtime->m_CameraToPos = info->m_Frame.m_Pos;
        runtime->m_CameraToHalfFovX = info->m_Fov;
        runtime->m_CameraToZNear = info->m_NearPlane;
        runtime->m_CameraToZFar = info->m_FarPlane;

        CRoomCamera* const camera = runtime->m_Camera;
        const float* const orient = reinterpret_cast<const float*>(camera->GetOrientation());
        RoomCameraMath()->MatrixToQuaternion(runtime->m_CameraFromQuat,
                                             *reinterpret_cast<Matrix const*>(orient));
        runtime->m_CameraFromPos = *camera->GetPosition();
        runtime->m_CameraFromHalfFovX = camera->GetHalfFovXDeg();
        runtime->m_CameraFromZNear = camera->GetZNear();
        return camera->GetZFar();
    }

    // FUN_00556cd0 on the +0x500 camera with {Orient, Pos} (orientation first, as retail packs
    // the 0x30-byte frame on its stack), then FUN_00556ce0 / 556e00 / 556f10.
    void ApplyRoomCameraFrame(CRoomRuntime* runtime, Matrix const& orient, Vector const* pos,
                              float halfFovX, float zNear, float zFar)
    {
        float transform[12];
        memcpy(transform, &orient, sizeof(float) * 9);
        memcpy(transform + 9, pos, sizeof(float) * 3);
        RoomCameraSetTransform(runtime->m_Camera, transform);
        RoomCameraSetHalfFovX(runtime->m_Camera, halfFovX);
        RoomCameraSetZNear(runtime->m_Camera, zNear);
        RoomCameraSetZFar(runtime->m_Camera, zFar);
    }

    // |A - B| < Eps, unrounded; not-less or NaN fails.
    bool CameraMoveNear(float a, float b, double eps)
    {
        return fabs((double)a - (double)b) < eps;
    }

    // DAT_005cbfc0 / DAT_005cbfb8 / DAT_005cbfb0 (doubles holding 1e-7f / 1e-4f / 1e-5f).
    double const CAMERA_POS_EPS = (double)(1e-7f);
    double const CAMERA_FOV_EPS = (double)(1e-4f);
    double const CAMERA_QUAT_EPS = (double)(1e-5f);

    // FUN_0044bd50 (thiscall, RET 4) -- true when a RoomData camera of that name exists and the
    // +0x500 camera already stands on it: the same ends and tolerances FUN_0044ba60 tests, on
    // stack copies (nothing in the runtime is written). No camera of that name -> false.
    bool IsRoomCameraAt(CRoomRuntime* runtime, char const* cameraName)
    {
        RoomCameraInfo const* const info = FindRoomDataCamera(runtime, cameraName);
        if (info == nullptr)
            return false;
        Quaternion toQuat;
        RoomCameraMath()->MatrixToQuaternion(toQuat,
                                             info->m_Frame.m_Orient);
        CRoomCamera* const camera = runtime->m_Camera;
        Quaternion fromQuat;
        RoomCameraMath()->MatrixToQuaternion(fromQuat,
                                             *camera->GetOrientation());
        Vector fromPos;
        fromPos = *camera->GetPosition();
        float const fromHalfFovX = camera->GetHalfFovXDeg();
        float const fromZNear = camera->GetZNear();
        float const fromZFar = camera->GetZFar();
        return CameraMoveNear(info->m_Frame.m_Pos.x, fromPos.x, CAMERA_POS_EPS) &&
               CameraMoveNear(info->m_Frame.m_Pos.y, fromPos.y, CAMERA_POS_EPS) &&
               CameraMoveNear(info->m_Frame.m_Pos.z, fromPos.z, CAMERA_POS_EPS) &&
               CameraMoveNear(info->m_Fov, fromHalfFovX, CAMERA_FOV_EPS) &&
               CameraMoveNear(info->m_NearPlane, fromZNear, CAMERA_POS_EPS) &&
               CameraMoveNear(info->m_FarPlane, fromZFar, CAMERA_POS_EPS) &&
               CameraMoveNear(toQuat.w, fromQuat.w, CAMERA_QUAT_EPS) &&
               CameraMoveNear(toQuat.x, fromQuat.x, CAMERA_QUAT_EPS) &&
               CameraMoveNear(toQuat.y, fromQuat.y, CAMERA_QUAT_EPS) &&
               CameraMoveNear(toQuat.z, fromQuat.z, CAMERA_QUAT_EPS);
    }
}

bool CRoomRuntime::SnapCamera(char const* cameraName)
{
    // FUN_0044c290. Any move stops before the lookup.
    m_CameraMoving = 0;
    g_NNKeepPanelOpen = 0;
    RoomCameraInfo const* const info = FindRoomDataCamera(this, cameraName);
    if (info == nullptr)
        return false;

    m_CameraFromZFar = SetCameraMoveEnds(this, info);

    // The destination goes back through the quaternion (slot 0x54), as retail.
    Matrix orient;
    RoomCameraMath()->QuaternionToMatrix(orient, m_CameraToQuat);
    ApplyRoomCameraFrame(this, orient, &m_CameraToPos, m_CameraToHalfFovX,
                         m_CameraToZNear, m_CameraToZFar);
    return true;
}

bool CRoomRuntime::TrackCamera(char const* cameraName, RoomCameraDoneCallback done, void* a,
                               void* b)
{
    // FUN_0044ba60.
    if (m_CameraMoving != 0)
        return false;
    RoomCameraInfo const* const info = FindRoomDataCamera(this, cameraName);
    if (info == nullptr)
        return false;

    m_CameraMoving = 1;
    g_NNKeepPanelOpen = 1;
    m_CameraMoveElapsed = 0.0f;
    m_CameraMoveDuration = 2.0f;

    float const fromZFar = SetCameraMoveEnds(this, info);
    m_CameraFromZFar = fromZFar;
    m_CameraDone = done;
    m_CameraDoneA = a;
    m_CameraDoneB = b;

    // When the camera is already there (a NaN keeps the move) the move is dropped again. The far
    // test uses the slot 9 value itself, before it went through +0x1394 (the same float).
    double const POS_EPS = CAMERA_POS_EPS;
    double const FOV_EPS = CAMERA_FOV_EPS;
    double const QUAT_EPS = CAMERA_QUAT_EPS;
    if (CameraMoveNear(m_CameraToPos.x, m_CameraFromPos.x, POS_EPS) &&
        CameraMoveNear(m_CameraToPos.y, m_CameraFromPos.y, POS_EPS) &&
        CameraMoveNear(m_CameraToPos.z, m_CameraFromPos.z, POS_EPS) &&
        CameraMoveNear(m_CameraToHalfFovX, m_CameraFromHalfFovX, FOV_EPS) &&
        CameraMoveNear(m_CameraToZNear, m_CameraFromZNear, POS_EPS) &&
        CameraMoveNear(m_CameraToZFar, fromZFar, POS_EPS) &&
        CameraMoveNear(m_CameraFromQuat.x, m_CameraToQuat.x, QUAT_EPS) &&
        CameraMoveNear(m_CameraFromQuat.y, m_CameraToQuat.y, QUAT_EPS) &&
        CameraMoveNear(m_CameraFromQuat.z, m_CameraToQuat.z, QUAT_EPS) &&
        CameraMoveNear(m_CameraFromQuat.w, m_CameraToQuat.w, QUAT_EPS))
    {
        m_CameraMoving = 0;
        g_NNKeepPanelOpen = 0;
    }

    return m_CameraMoving != 0;
}

void CRoomRuntime::UpdateCameraMove(float delta)
{
    // FUN_00449990.
    if (m_CameraMoving == 0)
        return;

    // Stored as a float; the unrounded sum is compared (a NaN is not done).
    double const elapsed = (double)delta +
                           (double)m_CameraMoveElapsed;
    m_CameraMoveElapsed = (float)elapsed;
    bool const done = elapsed > (double)m_CameraMoveDuration;

    // The skip latch is FUN_00454910.
    if ((GFScriptSequenceSkipLatch() && m_CameraMoveSkippable != 0) || done)
    {
        m_CameraMoving = 0;
        g_NNKeepPanelOpen = 0;
        Matrix orient;
        RoomCameraMath()->QuaternionToMatrix(orient, m_CameraToQuat);
        ApplyRoomCameraFrame(this, orient, &m_CameraToPos, m_CameraToHalfFovX,
                             m_CameraToZNear, m_CameraToZFar);
        if (m_CameraDone != nullptr)
            m_CameraDone(m_CameraDoneA, m_CameraDoneB, 0);
        return;
    }

    // DAT_005c8a5c pi, DAT_005c75dc 1.0, DAT_005c75e0 0.5, all floats; T is stored as a float.
    double const phase = (double)m_CameraMoveElapsed /
                         (double)m_CameraMoveDuration *
                         (double)3.14159274101257324f;
    float const t = (float)(1.0 - (cos(phase) + 1.0) * 0.5);

    // Pos = (To - From) * T + From. x's product and z's difference are rounded to floats on the
    // way, y stays on the x87 stack throughout.
    double const deltaX = (double)m_CameraToPos.x -
                          (double)m_CameraFromPos.x;
    double const deltaY = (double)m_CameraToPos.y -
                          (double)m_CameraFromPos.y;
    float const deltaZ = (float)((double)m_CameraToPos.z -
                                            (double)m_CameraFromPos.z);
    float const scaledX = (float)(deltaX * (double)t);
    Vector pos;
    pos.x = (float)((double)scaledX +
                                (double)m_CameraFromPos.x);
    pos.y = (float)(deltaY * (double)t +
                                (double)m_CameraFromPos.y);
    pos.z = (float)((double)deltaZ * (double)t +
                                (double)m_CameraFromPos.z);

    // Slerp (slot 0x58), back to a matrix (slot 0x54).
    Quaternion quat;
    RoomCameraMath()->QuatSlerp(quat, m_CameraFromQuat, m_CameraToQuat, t);
    Matrix orient;
    RoomCameraMath()->QuaternionToMatrix(orient, quat);
    float transform[12];
    memcpy(transform, &orient, sizeof(float) * 9);
    memcpy(transform + 9, &pos, sizeof(float) * 3);
    RoomCameraSetTransform(m_Camera, transform);

    // Each (To - From) * T + From rounded once.
    RoomCameraSetHalfFovX(m_Camera,
                          (float)(((double)m_CameraToHalfFovX -
                                              (double)m_CameraFromHalfFovX) *
                                                 (double)t +
                                             (double)m_CameraFromHalfFovX));
    RoomCameraSetZNear(m_Camera,
                       (float)(((double)m_CameraToZNear -
                                           (double)m_CameraFromZNear) *
                                              (double)t +
                                          (double)m_CameraFromZNear));
    RoomCameraSetZFar(m_Camera,
                      (float)(((double)m_CameraToZFar -
                                          (double)m_CameraFromZFar) *
                                             (double)t +
                                         (double)m_CameraFromZFar));
}

// LAB_0044ad80 (Event::Handler slot 0 of the +0x30 face; retail's offsets are 0x30 lower because
// ECX is the face). Id 0xf with a camera move running finishes the move at once, as
// FUN_00449990's end does.
bool CRoomRuntime::OnEvent(unsigned msgID)
{
    if (msgID != USER_CANCEL || m_CameraMoving == 0)
        return false;
    m_CameraMoving = 0;
    g_NNKeepPanelOpen = 0;
    Matrix orient;
    RoomCameraMath()->QuaternionToMatrix(orient, m_CameraToQuat);
    ApplyRoomCameraFrame(this, orient, &m_CameraToPos, m_CameraToHalfFovX, m_CameraToZNear,
                         m_CameraToZFar);
    if (m_CameraDone != nullptr)
        m_CameraDone(m_CameraDoneA, m_CameraDoneB, 0);
    return true;
}

bool CRoomRuntime::TrackScriptCamera(int arg0, RoomCameraDoneCallback done, void* a, void* b,
                                     unsigned char arg4)
{
    // FUN_0044bfd0 -- a step along the room's numbered "Camera_Track_%d" cameras, +0x13a4 the
    // current number (0 = none yet). Only Arg0's low byte is tested: set steps
    // forward, clear backward. bArg4: when the camera already stands on the chosen one
    // (FUN_0044bd50), the step is repeated from there with bArg4 clear, and that answer is
    // returned. Otherwise the answer is FUN_0044ba60's move to it.
    bool const forward = (unsigned char)arg0 != 0;
    char const* const FIRST_TRACK = "Camera_Track_1"; // s_Camera_Track_1_005cb893+1
    char name[0x100];

    if (m_TrackCameraIndex == 0)
    {
        // The first step goes to Camera_Track_1.
        m_TrackCameraIndex = 1;
        if (arg4 != 0 && IsRoomCameraAt(this, FIRST_TRACK))
            return TrackScriptCamera(arg0, done, a, b, 0);
        return TrackCamera(FIRST_TRACK, done, a, b);
    }

    if (forward)
    {
        m_TrackCameraIndex += 1;
        sprintf(name, "Camera_Track_%d", m_TrackCameraIndex);
        if (arg4 != 0 && IsRoomCameraAt(this, name))
            return TrackScriptCamera(arg0, done, a, b, 0);
        if (TrackCamera(name, done, a, b))
            return true;
        // No such camera, or already there -> back to 1.
        m_TrackCameraIndex = 1;
        if (arg4 != 0 && IsRoomCameraAt(this, FIRST_TRACK))
            return TrackScriptCamera(arg0, done, a, b, 0);
        return TrackCamera(FIRST_TRACK, done, a, b);
    }

    m_TrackCameraIndex -= 1;
    if (m_TrackCameraIndex == 0)
    {
        // Below 1 wraps to the highest number whose camera exists
        // (counting up from 1 until a name has no RoomData camera; 0 when there is none).
        for (;;)
        {
            m_TrackCameraIndex += 1;
            sprintf(name, "Camera_Track_%d", m_TrackCameraIndex);
            if (FindRoomDataCamera(this, name) == nullptr)
                break;
        }
        m_TrackCameraIndex -= 1;
    }

    // The repeat passes Arg0 = 0 (backward).
    sprintf(name, "Camera_Track_%d", m_TrackCameraIndex);
    if (arg4 != 0 && IsRoomCameraAt(this, name))
        return TrackScriptCamera(0, done, a, b, 0);
    return TrackCamera(name, done, a, b);
}

unsigned char RoomControlStartScriptRan(CRoomRuntime* runtime)
{
    // Read inline by FUN_005588a0.
    return runtime->m_SceneFlags[ROOM_START_SCRIPT_RAN];
}

void CRoomRuntime::RequestCharacterScripts()
{
    // FUN_0044ad70. Read by the room update LAB_0044ab70, which then runs the room characters'
    // start script once.
    m_SceneFlags[ROOM_START_SCRIPT_REQUESTED] = 1;
}

unsigned GetRoomRuntimeRoomID(CRoomRuntime* runtime)
{
    // +0x38.
    return runtime->m_RoomID;
}

CCharacterObject* CRoomRuntime::FindCharacterByKey(unsigned key)
{
    // FUN_00449c90: the first slot whose character's record key (+0x154) is Key.
    int slot = 0;
    for (slot = 0; slot < 0x40; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character != nullptr && character->m_Props.m_Key == key)
            return character;
    }
    return nullptr;
}

CCharacterObject* CRoomRuntime::PlayerCharacter()
{
    // FUN_00449cd0: the first character on a placement (+0x1b8) whose char type (+0x34) is 1.
    int slot = 0;
    for (slot = 0; slot < 0x40; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character == nullptr)
            continue;
        CharPlaceInfo const* const placement = character->m_Placement;
        if (placement != nullptr && placement->m_CharType == SETPOINT_CHAR_PC)
            return character;
    }
    return nullptr;
}

CCharacterObject* CRoomRuntime::FindCharacterByRole(int role)
{
    // FUN_00449d10: the first character whose role (+0x300) is Role.
    int slot = 0;
    for (slot = 0; slot < 0x40; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character != nullptr && character->m_Role == role)
            return character;
    }
    return nullptr;
}

CCharacterObject* CRoomRuntime::FindCharacterByName(char const* name)
{
    // FUN_00449d50: the first character on a placement whose setpoint segment
    // (SetpointProperties::extract_from_name, +0x08) is Name (DACOM stricmp).
    int slot = 0;
    for (slot = 0; slot < 0x40; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character == nullptr)
            continue;
        CharPlaceInfo const* const placement = character->m_Placement;
        if (placement == nullptr)
            continue;
        SetpointProperties setpoint;
        setpoint.ExtractFromName(placement->m_Name);
        if (_stricmp(setpoint.m_Segment, name) == 0)
            return character;
    }
    return nullptr;
}

void CRoomRuntime::DeleteCharacter(int slot)
{
    // FUN_00449e10.
    CCharacterObject* const character = m_Characters[slot];
    if (character == nullptr)
        return;
    // Its placement freed again (FUN_00435b20).
    if (character->m_PlacementIndex != -1)
        m_Placements[character->m_PlacementIndex].character = nullptr;
    delete m_Characters[slot];
    m_Characters[slot] = nullptr;
}

void CRoomRuntime::UpdateCharacter(CharacterProperties const& props)
{
    // FUN_00449e60. Only this room's records with a costume (FUN_00435b40).
    if (props.m_RoomID != m_RoomID)
        return;
    if (!CostumeHasParts(props.m_Cost))
        return;

    int slot = 0;
    for (slot = 0; slot < 0x40; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character != nullptr && character->m_Props.m_Key == props.m_Key)
            break;
    }
    if (slot < 0x40)
    {
        // Updated in place: the hotspot re-gated (FUN_00445a60) and the record's idle script
        // made the own one (FUN_00445580 with 0).
        CCharacterObject* const character = m_Characters[slot];
        character->m_Props.Destroy();
        character->m_Props = props;
        character->UpdateHotspotEnabled();
        m_Characters[slot]->SetOwnScript(props.m_Script, 0);
        return;
    }

    // The first empty slot takes a new character (FUN_00435960).
    int freeValue = -1;
    for (slot = 0; slot < 0x40; ++slot)
    {
        if (m_Characters[slot] == nullptr)
        {
            freeValue = slot;
            break;
        }
    }
    // Retail (00449ee0 `mov [ebp+esi*4+518h],eax` with esi = -1) creates the character also when
    // all 0x40 slots are taken and stores it over the four m_SceneFlags bytes in front of the
    // array, where no slot owns it. The port creates nothing then; the record is left out the
    // way a record without a costume is.
    if (freeValue == -1)
        return;
    CCharacterObject* const character = CreatePlacedCharacter(m_Placements, props, this);
    m_Characters[freeValue] = character;
}

namespace
{
    // The m_SceneAmbient / m_SceneTraffic / m_SceneOnce slots of CRoomRuntime (room_control.h).
    constexpr int ROOM_SCENE_SLOTS = 0x10;
    static_assert(sizeof(CRoomRuntime::m_SceneAmbient) / sizeof(char*) == ROOM_SCENE_SLOTS,
                  "scene slots");

    // FUN_0044a540's three sequence loops: a sequence per path (findable only for the ambient
    // ones), the script added with an identity frame and no engine (loaded from the path). The
    // count is re-read from the room after every sequence, hence the reference.
    void PlayRoomSceneList(CRoomRuntime* runtime, char* const* paths,
                           unsigned char const* flags, int const& count, unsigned char findable,
                           int kind, unsigned char loop)
    {
        int index = 0;
        for (index = 0; index < count; ++index)
        {
            GFScriptSequence* const sequence =
                g_GFScriptManager.CreateSequence(runtime, findable);
            Csys frame;
            frame.SetIdentity();
            sequence->AddScript(paths[index], kind, &frame, nullptr);
            sequence->m_BindMode = 0;
            sequence->m_Loop = loop;
            sequence->m_Letterbox = 0;
            sequence->m_ApplySpatial = 1;
            sequence->m_RestoreCamera = 0;
            sequence->m_Priority = 0;
            sequence->m_SoundsUseFade = flags[index];
            sequence->Play();
        }
    }
}

// FUN_00449f40 -- the room character whose script behaviour is a start script. Each index gets
// a fresh walk to it. A character whose behaviour id the room does not hold is skipped (retail
// reads +0x09 through null). No break: the last such character wins. Callers: FUN_0044a540,
// FUN_0044aca0, the room update LAB_0044ab70.
bool CRoomRuntime::FindStartScript(int* outCharacterKey, int* outBehaviorKey)
{
    *outCharacterKey = 0;
    *outBehaviorKey = -1;
    bool found = false;
    MirrorPropertyBucket<CharacterProperties>* const characters =
        GetClientLocationRoomCharacters(m_RoomID);
    MirrorPropertyBucket<ScriptBehavior>* const behaviors =
        GetClientLocationRoomScriptBehaviors(m_RoomID);

    int characterCount = 0;
    MetaNode<CharacterProperties>* characterCursor = nullptr;
    while (characters->m_List.Traverse(characterCursor, true))
        ++characterCount;

    int characterIndex = 0;
    for (characterIndex = 0; characterIndex < characterCount; ++characterIndex)
    {
        CharacterProperties const* character = nullptr;
        int step = 0;
        characterCursor = nullptr;
        while (characters->m_List.Traverse(characterCursor, true))
        {
            if (step == characterIndex)
            {
                character = characterCursor->data;
                break;
            }
            ++step;
        }
        unsigned const behaviorID = character->m_BehaviorID;
        if (behaviorID == 0xffffffff)
            continue;

        ScriptBehavior const* behavior = nullptr;
        MetaNode<ScriptBehavior>* behaviorCursor = nullptr;
        while (behaviors->m_List.Traverse(behaviorCursor, true))
        {
            if ((unsigned)behaviorCursor->data->m_BehaviorID == behaviorID)
            {
                behavior = behaviorCursor->data;
                break;
            }
        }
        // Retail (FUN_00449f40, 0044a000 `cmp byte ptr [edx+9],1` with edx = 0) reads the flag
        // through null when the room has no behaviour with this id; the port skips the character,
        // as it skips one without a behaviour (-1) above.
        if (behavior == nullptr)
            continue;
        if (behavior->m_Autoplay == 1)
        {
            *outCharacterKey = (int)character->m_Key;
            *outBehaviorKey = behavior->m_BehaviorID;
            found = true;
        }
    }
    return found;
}

// The "found" tail both FUN_0044aca0 and LAB_0044ab70 inline. No live character with the key ->
// nothing (retail reads +0x1b8 through null). FUN_00435dd0, then IServer slot 41.
static void RoomControlRunStartScript(CRoomRuntime* runtime, int characterKey, int behaviorKey)
{
    CCharacterObject* character = nullptr;
    int slot = 0;
    for (slot = 0; slot < 0x40; ++slot)
    {
        CCharacterObject* const candidate = runtime->m_Characters[slot];
        if (candidate != nullptr && candidate->m_Props.m_Key == (unsigned)characterKey)
        {
            character = candidate;
            break;
        }
    }
    // Retail (FUN_0044aca0 0044ad21 and LAB_0044ab70, `mov eax,[edi+1b8h]` with edi = 0) reads
    // the placement through null when no live character has the key. The port then does
    // nothing: no script, no GFObjSelect, the "start script ran" flag stays clear.
    if (character == nullptr)
        return;
    StartCharacterBehaviorScript(character, runtime, character->m_Placement,
                                 (unsigned)behaviorKey, nullptr, nullptr);
    GetLocalServerInterface()
        ->GFObjSelect((unsigned)characterKey, GetPlayerConnectionID());
    runtime->m_SceneFlags[ROOM_START_SCRIPT_RAN] = 1;
}

// FUN_0044a540 -- start the room's scene scripts: the RoomData "scene =" records and the room
// state's ambient scripts (FUN_0043aff0) are collected and played; retail has no bound check
// (0044a59d..0044a63c) and writes a 17th script of a kind past its 0x10 slots, over the flags
// and the count; the port leaves out a script once its kind is full. A room character with a
// start script (FUN_00449f40) skips the ship, goods-cart and character scripts.
void CRoomRuntime::StartScenes()
{
    RoomData* const room = this->m_Room;
    int recordIndex = 0;
    for (recordIndex = 0; recordIndex < (int)room->m_AmbientScripts.size();
         ++recordIndex)
    {
        AmbientScriptInfo const& record = *room->m_AmbientScripts[recordIndex];
        if (!RtcSlider::IsEnabled((unsigned long)record.m_Priority))
            continue;
        if (record.m_Type == AMBIENT_SCRIPT_AMBIENT)
        {
            if (m_SceneAmbientCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneAmbient[m_SceneAmbientCount], record.m_Path);
            m_SceneAmbientFlag[m_SceneAmbientCount] = 1;
            ++m_SceneAmbientCount;
        }
        else if (record.m_Type == AMBIENT_SCRIPT_TRAFFIC)
        {
            if (m_SceneTrafficCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneTraffic[m_SceneTrafficCount], record.m_Path);
            m_SceneTrafficFlag[m_SceneTrafficCount] = 1;
            ++m_SceneTrafficCount;
        }
        else if (record.m_Type == AMBIENT_SCRIPT_ONCE)
        {
            if (m_SceneOnceCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneOnce[m_SceneOnceCount], record.m_Path);
            m_SceneOnceFlag[m_SceneOnceCount] = 1;
            ++m_SceneOnceCount;
        }
    }

    MirrorPropertyBucket<AmbientScriptProperties>* const scripts =
        GetClientLocationRoomAmbientScripts(m_RoomID);
    int nodeCount = 0;
    MetaNode<AmbientScriptProperties>* cursor = nullptr;
    while (scripts->m_List.Traverse(cursor, true))
        ++nodeCount;
    int nodeIndex = 0;
    for (nodeIndex = 0; nodeIndex < nodeCount; ++nodeIndex)
    {
        // A walk that ran out would read through null; NodeIndex < NodeCount keeps it reachable.
        AmbientScriptProperties const* script = nullptr;
        int step = 0;
        cursor = nullptr;
        while (scripts->m_List.Traverse(cursor, true))
        {
            if (step == nodeIndex)
            {
                script = cursor->data;
                break;
            }
            ++step;
        }
        if (script->m_ScriptID == AMBIENT_SCRIPT_AMBIENT)
        {
            if (m_SceneAmbientCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneAmbient[m_SceneAmbientCount], script->m_Name);
            m_SceneAmbientFlag[m_SceneAmbientCount] =
                (unsigned char)script->m_Flag;
            ++m_SceneAmbientCount;
        }
        else if (script->m_ScriptID == AMBIENT_SCRIPT_TRAFFIC)
        {
            if (m_SceneTrafficCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneTraffic[m_SceneTrafficCount], script->m_Name);
            m_SceneTrafficFlag[m_SceneTrafficCount] =
                (unsigned char)script->m_Flag;
            ++m_SceneTrafficCount;
        }
        else if (script->m_ScriptID == AMBIENT_SCRIPT_ONCE)
        {
            if (m_SceneOnceCount >= ROOM_SCENE_SLOTS)
                continue;
            MallocStrcpy(&m_SceneOnce[m_SceneOnceCount], script->m_Name);
            m_SceneOnceFlag[m_SceneOnceCount] =
                (unsigned char)script->m_Flag;
            ++m_SceneOnceCount;
        }
    }

    PlayRoomSceneList(this, m_SceneAmbient, m_SceneAmbientFlag,
                      m_SceneAmbientCount, 1, 0, 1);
    PlayRoomSceneList(this, m_SceneTraffic, m_SceneTrafficFlag,
                      m_SceneTrafficCount, 0, 5, 0);
    PlayRoomSceneList(this, m_SceneOnce, m_SceneOnceFlag,
                      m_SceneOnceCount, 0, 0, 0);

    int startCharacterKey = 0;
    int startBehaviorKey = -1;
    if (FindStartScript(&startCharacterKey, &startBehaviorKey))
    {
        RoomControlSetLandingPending(0);
        return;
    }

    if (m_ShipPads.PlayLanding()) // FUN_00448a20
        m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = 1;

    if (GFObjectShip() != nullptr && room->m_GoodscartScript != nullptr &&
        RtcSlider::IsEnabled((unsigned long)room->m_GoodscartPriorityID))
    {
        GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(this, 0);
        Csys frame;
        frame.SetIdentity();
        sequence->AddScript(room->m_GoodscartScript, 0, &frame, nullptr);
        sequence->m_PropsToRoom = 1;
        sequence->m_BindMode = 0;
        sequence->m_Letterbox = 1;
        sequence->m_ApplySpatial = 1;
        sequence->m_RestoreCamera = 1;
        sequence->m_Priority = 0;
        sequence->m_Transition = 1;
        sequence->Play();
        m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = 1;
    }

    // +0x515 is set after each character, even when no sequence could be made.
    int slot = 0;
    for (slot = 0; slot < 0x40; ++slot)
    {
        CCharacterObject* const character = m_Characters[slot];
        if (character == nullptr)
            continue;
        if (character->m_PlacementIndex == -1)
            continue;
        char const* const startScript =
            m_Placements[character->m_PlacementIndex].info->m_StartScript;
        if (startScript == nullptr || startScript[0] == '\0')
            continue;
        GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(this, 0);
        if (sequence != nullptr)
        {
            Csys frame;
            frame.m_Pos = {0.0f, 0.0f, 0.0f};
            MatrixSetIdentity(frame.m_Orient);
            sequence->AddScript(startScript, 0, &frame, nullptr);
            sequence->m_Mirror.Add(m_Characters[slot], nullptr);
            sequence->m_BindMode = 1;
            sequence->m_Letterbox = 1;
            sequence->m_ApplySpatial = 1;
            sequence->m_RestorePlayer = 0;
            sequence->m_RestoreCamera = 1;
            sequence->m_Priority = 0;
            sequence->m_DuckAmbient = 0;
            sequence->m_DuckMusic = 0;
            sequence->m_Transition = 1;
            sequence->Play();
        }
        m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] = 1;
    }

    RoomControlSetLandingPending(0);
}

void CRoomRuntime::PlayScenes()
{
    // FUN_0044aca0.
    StartScenes();
    if (m_SceneFlags[ROOM_ENTRY_SCRIPT_STARTED] != 0)
        return;
    if (m_SceneFlags[ROOM_START_SCRIPT_CHECKED] != 0)
        return;
    int characterKey = 0;
    int behaviorKey = -1;
    if (FindStartScript(&characterKey, &behaviorKey))
        RoomControlRunStartScript(this, characterKey, behaviorKey);
    m_SceneFlags[ROOM_START_SCRIPT_CHECKED] = 1;
}

// FUN_0044d200 -- the count is re-read each pass and the entries are not null-tested.
void CRoomRuntime::UpdateButtons(float delta)
{
    int index = 0;
    for (index = 0; index < m_ControllerCount; ++index)
        m_Controllers[index]->Update(delta);
}

void CRoomRuntime::Update(double deltaSeconds)
{
    // LAB_0044ab70 (RoomControl slot 5). Called every frame by the gameflow RoomObject walk
    // FUN_00558ac0. The double is narrowed to float once and every callee receives that float.
    float const delta = (float)deltaSeconds;

    UpdateCameraMove(delta);

    // A restarted character start script (+0x516, FUN_0044ad70).
    if (m_SceneFlags[ROOM_START_SCRIPT_REQUESTED] != 0)
    {
        if (m_SceneFlags[ROOM_START_SCRIPT_CHECKED] == 0)
        {
            int characterKey = 0;
            int behaviorKey = -1;
            if (FindStartScript(&characterKey, &behaviorKey))
                RoomControlRunStartScript(this, characterKey, behaviorKey);
            m_SceneFlags[ROOM_START_SCRIPT_CHECKED] = 1;
        }
        m_SceneFlags[ROOM_START_SCRIPT_REQUESTED] = 0;
    }

    // FUN_00557860 on each light; the count is re-read every iteration.
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0 && GetGameOption(GAME_OPT_FLASHLIGHTS) > 0)
    {
        int index = 0;
        for (index = 0; index < m_FlashlightCount; ++index)
            m_Flashlights[index]->Update(delta);
    }

    UpdateButtons(delta);
}

namespace
{
    // DAT_00668ab0 -- FUN_004489f0's byte: the player's ship plays its pad's landing script in
    // the next room that starts its scenes (FUN_00448a20).
    unsigned char g_RoomControlLandingPending = 0;
}

void RoomControlSetLandingPending(unsigned char value)
{
    // FUN_004489f0.
    g_RoomControlLandingPending = value;
}

// ---------------------------------------------------------------------------
// The ship-pad table (Runtime+0x1020).
// ---------------------------------------------------------------------------

void RoomShipPad::Clear()
{
    // FUN_004486d0. +0x08 first, then +0x0c.
    if (m_Ship != nullptr)
    {
        delete m_Ship;
        m_Ship = nullptr;
    }
    if (m_ForSale != nullptr)
    {
        delete m_ForSale;
        m_ForSale = nullptr;
    }
}

void RoomShipPad::CreatePlayerShip()
{
    // FUN_004487f0. The description's ctor is FUN_00446bf0, its dtor FUN_00446c50.
    ObjectShipDesc desc;
    desc.pos = m_Place->m_Frame.m_Pos;
    desc.orient = m_Place->m_Frame.m_Orient;
    desc.shadow = 1;
    desc.floorHeight = m_Place->m_Frame.m_Pos.y; // +0x3c, the pad's y
    MallocStrcpy(&desc.launchScript, m_Place->m_LaunchingScript);
    desc.ship = Archetype::GetShip(GetPlayerShipArchetypeIDRetail()); // FUN_004c3e10
    desc.equipment = &GetPlayerEquipDescListRetail();                  // FUN_004c4060
    m_Ship = new CObjectShip(m_Room, desc); // operator new(0xb0), FUN_00446ef0
}

void RoomShipPad::CreateForSaleShip(unsigned goodID)
{
    // FUN_00448700. The description's ctor is FUN_00443770.
    DealerShipDesc desc;
    desc.pos = m_Place->m_Frame.m_Pos;
    desc.orient = m_Place->m_Frame.m_Orient;
    desc.shadow = 1;
    desc.height = m_Place->m_Frame.m_Pos.y;
    // None of the three lookups is null-tested, as retail.
    CGoodInfo const* const package = GoodList::FindByID(goodID);
    CGoodInfo const* const hull = GoodList::FindByID(package->m_HullGoodID);
    desc.ship = Archetype::GetShip(hull->m_ShipArchID);
    // Retail hands the GoodInfo's own +0x94 addon list. No retail ABI: the port's GoodInfo
    // keeps the addons in a vector (common_goods.h), so they are copied into an EquipDescList
    // first, as NN_Dealer does.
    EquipDescList addons;
    addons.m_Items.assign(package->m_AddonLow.begin(), package->m_AddonLow.end());
    desc.loadout = &addons;
    m_ForSale = new CDealerShipObject(m_Room, desc); // operator new(0x64), FUN_004437d0
}

RoomShipPadTable::RoomShipPadTable()
    : m_Count(0), m_PlayerPad(-1)
{
    // The runtime's ctor calls FUN_004488d0 (Init) on this member; the vector itself is the
    // std::vector default state (FUN_004488d0 zeroes its three pointers).
}

void RoomShipPadTable::Init()
{
    // FUN_004488d0. It also zeroes the vector's pointers, already so from its default
    // construction.
    m_Count = 0;
    m_PlayerPad = -1;
}

RoomShipPadTable::~RoomShipPadTable()
{
    // FUN_004488f0: erase(begin, end), each pad through its element dtor FUN_004486d0 (inlined).
    // The port's pads have no destructor of their own (the only resize, FUN_00448a60, runs on
    // an empty table), so the element dtor runs here; std::vector frees the storage.
    size_t index = 0;
    for (index = 0; index < m_Pads.size(); ++index)
        m_Pads[index].Clear();
}

void RoomShipPadTable::Build(CRoomRuntime* runtime, ClientMarket* market)
{
    // FUN_00448a60.
    std::vector<ShipPlaceInfo*> const& placements = runtime->m_Room->m_ShipPlacements;
    m_Count = (int)placements.size();

    // FUN_00448ef0, then the temporary's element dtor.
    RoomShipPad blank = {};
    m_Pads.resize((size_t)m_Count, blank);
    blank.Clear();

    int index = 0;
    for (index = 0; index < m_Count; ++index)
    {
        m_Pads[index].m_Room = runtime;
        m_Pads[index].m_Place = placements[index];
    }

    int found = -1;
    for (index = 0; index < m_Count; ++index)
    {
        RoomShipPad const& pad = m_Pads[index];
        if (pad.m_Ship == nullptr && pad.m_ForSale == nullptr && pad.m_Place->m_IsPlayerShip)
        {
            found = index;
            break;
        }
    }
    m_PlayerPad = found;

    if (m_PlayerPad != -1 && GetPlayerShipArchetypeIDRetail() != 0 &&
        RtcSlider::IsEnabled("player_ship"))
    {
        m_Pads[m_PlayerPad].CreatePlayerShip();
    }

    // The market's ship packages (category 3, FUN_00437f70). FUN_0043a510's result is passed
    // on without a null test.
    std::list<ClientMarketGood const*> packages;
    ClientMarketCollectCategory(market, &packages, 3);

    // No free for-sale pad -> the package is skipped and the walk goes on.
    std::list<ClientMarketGood const*>::const_iterator it;
    for (it = packages.begin(); it != packages.end(); ++it)
    {
        int freePad = -1;
        for (index = 0; index < m_Count; ++index)
        {
            RoomShipPad const& pad = m_Pads[index];
            if (pad.m_Ship == nullptr && pad.m_ForSale == nullptr && pad.m_Place->m_IsForSale)
            {
                freePad = index;
                break;
            }
        }
        if (freePad != -1)
            m_Pads[freePad].CreateForSaleShip((*it)->info.goodID);
    }
}

bool RoomShipPadTable::HasLandingScript() const
{
    // FUN_00448a00.
    if (m_PlayerPad == -1)
        return false;
    return m_Pads[m_PlayerPad].m_Place->m_LandingScript != nullptr;
}

bool RoomShipPadTable::PlayLanding()
{
    // FUN_00448a20.
    if (g_RoomControlLandingPending == 0)
        return false;
    if (m_PlayerPad == -1)
        return false;
    RoomShipPad const& pad = m_Pads[m_PlayerPad];
    char const* const script = pad.m_Place->m_LandingScript;
    if (script == nullptr)
        return false;
    if (pad.m_Ship == nullptr)
        return false;
    pad.m_Ship->PlayLandingScript(script);
    return true;
}

bool CRoomRuntime::HasLandingScript()
{
    // FUN_0044ab60, a thunk to FUN_00448a00.
    return m_ShipPads.HasLandingScript();
}

void ClearRoomObjectList()
{
    // FUN_00559380: every node unlinked and freed, the size decremented per node.
    g_RoomObjects.clear();
}

// FUN_004498b0 (thiscall, no arguments) -- start every RoomData animation found in the room's
// main script: play it on the main instance into +0x64 and evaluate it at -2 (looped with
// flag 2 when RoomData+0x94 marks it); FDUMP an error for a name the script does not have.
void CRoomRuntime::StartAnimations()
{
    RoomData* room = this->m_Room;
    int index = 0;
    for (index = 0; index < room->m_AnimationCount; ++index)
    {
        char const* name = room->m_Animations[index];
        int const script = m_Scripts.Find(name); // FUN_00555b20
        if (script == -1)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: animation name %s is not present in room mesh",
                  g_RoomControlCpp, 0xed, name);
            continue;
        }
        unsigned long const playback = m_Scripts.Play(m_MainInstance, script);
        m_Handles64[index] = playback;
        unsigned long const flags = room->m_AnimationLoop[index] ? 2u : 0u;
        DALib::g_Anim->EvalPlayback(playback, flags, -2.0f, 1.0f, AsOpaqueDword(0),
                                  AsOpaqueDword(1.0f), AsOpaqueDword(1.0f), nullptr);
    }
}

namespace
{
    // .rdata 0x005cc01c -- the source path RoomControlHotspot.cpp hands FDUMP.
    char const g_RoomControlHotspotCpp[] =
        "E:\\FL\\Scratch\\Source\\Client\\Gf\\RoomControlHotspot.cpp";
}

// FUN_0044ced0 (thiscall) -- one room button per RoomData hotspot (+0x40's vector at +0x194,
// its size re-read every pass) by the hotspot's behavior, appended at +0x1134 with its location
// (FUN_0043a4f0 = MakeLocationID(+0x34, room_switch), 0 without a room_switch) and behavior
// (FUN_0044d310). No bound on the 0x80 slots, as in retail. Caller: FUN_004496b0.
void CRoomRuntime::BuildButtons()
{
    Field_0x13a8 = 0;
    m_ControllerCount = 0;

    RoomData* const room = this->m_Room;
    size_t index = 0;
    for (index = 0; index < room->m_Hotspots.size(); ++index)
    {
        RoomButtonInfo const* const info = room->m_Hotspots[index];
        int const behavior = info->m_Behavior;
        // The next slot is cleared before the type test.
        m_Controllers[m_ControllerCount] = nullptr;

        CRoomButton* button = nullptr;
        switch (behavior)
        {
        case HOTSPOT_EXIT_DOOR:
            // operator_new(0x18), vftable 0x005cc068.
            button = new CExitDoorButton();
            break;
        case HOTSPOT_NEWS_VENDOR:
            // operator_new(0xc), FUN_0044d410.
            button = new CNewsVendorButton();
            break;
        case HOTSPOT_MISSION_VENDOR:
            // operator_new(0xc), FUN_0044d540.
            button = new CMissionVendorButton();
            break;
        case HOTSPOT_LAUNCH:
            // operator_new(0x18), vftable 0x005cc058.
            button = new CLaunchButton();
            break;
        case HOTSPOT_START_DEALER:
        case HOTSPOT_FRONT_DESK:
            // operator_new(0xc), FUN_0044d2c0.
            button = new CRoomButton();
            break;
        case HOTSPOT_START_SHIP_DEALER:
        case HOTSPOT_START_EQUIP_DEALER:
        case HOTSPOT_MOVE_RIGHT:
        case HOTSPOT_MOVE_LEFT:
        case HOTSPOT_VIRTUAL_ROOM:
        case HOTSPOT_REPAIR:
            // No button, the count unchanged.
            continue;
        default:
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown button behavior type [%d]",
                  g_RoomControlHotspotCpp, 0x5b, behavior);
            continue;
        }
        m_Controllers[m_ControllerCount] = button;

        unsigned location = 0;
        if (info->m_RoomSwitch != nullptr)
            location = MakeLocationID(m_BaseID, info->m_RoomSwitch);
        m_Controllers[m_ControllerCount]->Set(location, behavior);
        ++m_ControllerCount;
    }
}

// FUN_0044a3a0 (thiscall, no arguments) -- one FlashLight per resolved frame of every RoomData
// FlashLightSet record (RoomData+0x1a4), appended to +0x81c / +0x101c with no bound check. The
// lights of one set share a period and are staggered by "gap" along it.
void CRoomRuntime::LoadFlashlights()
{
    // The size is re-read every iteration.
    int setIndex = 0;
    for (setIndex = 0; setIndex < (int)m_Room->m_FlashLightSets.size();
         ++setIndex)
    {
        FlashLightSetInfo* set = m_Room->m_FlashLightSets[setIndex];
        // The resolved frame count (+0xe28).
        int const count = (int)set->m_Cursor;
        if (count <= 0)
            continue;

        // Period = (Count - 1) * gap (+0x10) + endpause (+0x18), rounded to float.
        float const period = (float)(
            (double)(count - 1) * (double)set->m_Gap +
            (double)set->m_EndPause);
        // DAT_005c8ba8 (0.0); a NaN period keeps Step 0.
        float step = 0.0f;
        if (period > 0.0)
            step = (float)((double)set->m_Gap /
                                      (double)period);

        Vector const black = {0.0f, 0.0f, 0.0f};
        // The count is re-read after every light.
        int lightIndex = 0;
        for (lightIndex = 0; lightIndex < (int)set->m_Cursor; ++lightIndex)
        {
            // operator new(0x7c), FUN_00557630; DAT_005cbf58 is the 0.25.
            float const phase =
                (float)(-((double)lightIndex * (double)step));
            float const bulbSize = (float)((double)set->m_Scale * 0.25);
            FlashLight* light = new FlashLight(reinterpret_cast<Vector const*>(&set->m_ColorR),
                                                 &black, period, phase, set->m_Blink, bulbSize,
                                                 set->m_Scale);
            // FUN_00557810 on the set's resolved frame (+0xe2c + LightIndex * 0x30).
            m_Flashlights[m_FlashlightCount] = light;
            m_Flashlights[m_FlashlightCount]->SetFrame(set->m_FinalFrames[lightIndex]);
            ++m_FlashlightCount;
        }
    }
}

CRoomRuntime* CreateRoomRuntime(RoomData* room)
{
    // operator new(0x13ac) then FUN_00449260. Retail leaves the bytes FUN_00449260 does not
    // write indeterminate; the port hands the ctor a zero-filled block instead.
    void* memory = operator new(sizeof(CRoomRuntime));
    memset(memory, 0, sizeof(CRoomRuntime));
    CRoomRuntime* runtime = new (memory) CRoomRuntime();

    // FUN_004496b0 (BaseId, RoomId). Retail finds the RoomData with FUN_0043a3d0(RoomId); the
    // caller already holds it.
    runtime->m_RoomID = room->m_RoomID;
    runtime->m_BaseID = room->m_BaseID;
    runtime->m_LocationBase = LookupClientLocationBase(runtime->m_BaseID);
    runtime->m_Room = room;
    runtime->m_MainInstance = ROOM_OBJECT_NO_INSTANCE;
    runtime->m_MainScript = 0xffffffff;
    runtime->LoadProps();
    room->Fixup(reinterpret_cast<long>(runtime->m_MainInstance));
    if (runtime->m_MainScript != 0xffffffff)
        runtime->m_Scripts.Load(runtime->m_MainScript); // FUN_00555bf0
    runtime->StartAnimations();

    // One FUN_00556fd0 wrapper per RoomData+0x144 light, no bound check.
    int lightIndex = 0;
    for (lightIndex = 0; lightIndex < (int)room->m_Lights.size(); ++lightIndex)
    {
        RoomLightInfo* light = room->m_Lights[lightIndex];
        runtime->m_RoomLights[lightIndex] = GFLightWrapperCreate(
            &light->m_Frame, reinterpret_cast<D3DLight8 const*>(&light->m_Mode),
            &light->m_Direction, light->m_Type);
    }
    runtime->m_RoomLightCount = (int)room->m_Lights.size();

    CRoomCamera* cam = RoomCameraCreate(); // FUN_00556be0
    runtime->m_Camera = cam;
    InstallRoomDataCamera(cam, room->m_Camera);

    BuildCharacterPlacements(runtime->m_Placements, room->m_CharacterPlacements);

    runtime->LoadFlashlights();

    // The base's market (FUN_0043a510) is not null-tested.
    runtime->m_ShipPads.Build(runtime, GetClientLocationBaseMarket(runtime->m_BaseID));

    runtime->BuildButtons();

    // The fade opened at the speed of its current duration (DAT_0061650c); DAT_005c89b8 is 1.0.
    SetFadeTarget(0.0f, (float)(1.0 / (double)GetFadeDuration()));
    SetLetterboxTarget(0.0f, 3.0f);     // FUN_0041a0f0
    SetClientMouseCursorDrawFlag(1);    // FUN_0041dda0
    runtime->RegisterEvent(USER_CANCEL);        // FUN_005760d0 on the +0x30 face
    MouseSetCursor("arrow", false);     // FUN_0041dde0
    // FUN_00558bf0, FUN_00558dd0, FUN_005592a0.
    HoldGameflowTime();
    ClearHoveredHotspot();
    UnlockHotspotInput();
    return runtime;
}

void DestroyRoomRuntime(CRoomRuntime* runtime)
{
    // FUN_00449400 (the deleting destructor; no null test). The three callers in
    // location_controller.cpp (UnloadLocationBase, the shutdown walk, UnloadClientLocationRoomState)
    // test the pointer before the delete.
    delete runtime;
}

ICamera* GetRoomRuntimeCamera(CRoomRuntime* runtime)
{
    return runtime != nullptr ? runtime->m_Camera : nullptr;
}

CRoomCamera* GetRoomRuntimeRoomCamera(CRoomRuntime* runtime)
{
    return runtime != nullptr ? runtime->m_Camera : nullptr;
}

// FUN_0044b450 (the camera argument is never read). Rebuilds the per-frame
// light list at +0x2e8 when the LIGHTING option is on.
void CRoomRuntime::CollectLights(ICamera* /*Camera*/)
{
    if (GetGameOption(GAME_OPT_LIGHTING) == 0)
        return;

    if (m_SingleLight != 0)
    {
        m_FrameAmbient.r = 0.0f;
        m_FrameAmbient.g = 0.0f;
        m_FrameAmbient.b = 0.0f;
        m_FrameLights[0] = m_RoomLights[m_SingleLightIndex];
        m_FrameLightCount = 1;
        return;
    }

    m_FrameAmbient.r = m_Room->m_AmbientColor.x;
    m_FrameAmbient.g = m_Room->m_AmbientColor.y;
    m_FrameAmbient.b = m_Room->m_AmbientColor.z;
    m_FrameLightCount = 0;

    int index = 0;
    for (index = 0; index < m_RoomLightCount; ++index)
    {
        GFLightWrapper* wrapper = m_RoomLights[index];
        if (wrapper == nullptr || wrapper->light == nullptr)
            continue;
        if (m_FrameLightCount >= 0x80)
            continue;
        m_FrameLights[m_FrameLightCount] = wrapper;
        ++m_FrameLightCount;
    }

    // Then every enabled script light (DAT_0066d130), same filter.
    const int count = GFLightRegistryCount();
    for (index = 0; index < count; ++index)
    {
        GFLightWrapper* wrapper = GFLightRegistryGet(index);
        if (wrapper == nullptr || wrapper->light == nullptr)
            continue;
        if (m_FrameLightCount >= 0x80)
            continue;
        m_FrameLights[m_FrameLightCount] = wrapper;
        ++m_FrameLightCount;
    }
}

int const* CRoomObject::GetAmbientOverride() const
{
    // FUN_00559590.
    if (m_AmbientSource == nullptr)
        return nullptr;
    return reinterpret_cast<int const*>(static_cast<unsigned char const*>(m_AmbientSource) + 0x6c);
}

// ---------------------------------------------------------------------------
// The material-batcher sink (Client\cmn\MaterialLib.cpp unit).
// ---------------------------------------------------------------------------

namespace
{
    // DAT_006166d4 -- raised by FUN_0041a670, dropped by FUN_0041a6b0; nothing reads it.
    unsigned char g_RoomBatchActive = 0;

    // DAT_006166bc -- the one IMaterialBatcherEvents the exe implements: vptr 0x005c9230 and a
    // reference count DAT_006166c0, both stored by the static initializer LAB_0041a610. While a
    // room's slot-7 pass runs it is the batcher's observer, and every queued record it flushes
    // relights its object (FUN_0044ae80) from the room and object stored with the record.
    struct CRoomBatcherSink final : public IMaterialBatcherEvents
    {
        unsigned long m_RefCount; // +0x04 DAT_006166c0

        CRoomBatcherSink()
            : m_RefCount(1)
        {
        }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            // LAB_0041a750: the interface table 0x005c9268 holds this one entry.
            if (strcmp(iid, Iids::g_MaterialBatcherEvents) == 0)
            {
                AddRef();
                *out = static_cast<IMaterialBatcherEvents*>(this);
                return GR_OK;
            }
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        unsigned long DACOM_API AddRef() override
        {
            // LAB_0051e8e0.
            ++m_RefCount;
            return m_RefCount;
        }

        unsigned long DACOM_API Release() override
        {
            // LAB_0041a800 (ICF-shared with FScriptCamSink::Release). Retail runs this body on
            // the static DAT_006166bc, whose count starts at 1 and only sees the batcher's
            // balanced AddRef / Release pairs, so the free is never reached; it is kept as retail.
            if (m_RefCount > 0)
                --m_RefCount;
            if (m_RefCount != 0)
                return m_RefCount;
            m_RefCount = 1;
            free(this);
            return 0;
        }

        void DACOM_API BeginFlush(unsigned char /*Clear*/) override
        {
            // LAB_00451370.
        }

        void DACOM_API EndFlush(unsigned char /*Clear*/) override
        {
            // LAB_00451370.
        }

        void DACOM_API BeginRecord(void* /*Material*/, void* object, void* room) override;

        void DACOM_API EndRecord(void* /*Material*/, void* /*Object*/, void* /*Room*/) override
        {
            // LAB_0041a630.
        }
    };

    CRoomBatcherSink g_RoomBatcherSink;

    // FUN_0041a670 -- observer on, the room pass flag up.
    void RoomBatcherBegin()
    {
        IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
        if (batcher == nullptr)
            return;
        g_RoomBatchActive = 1;
        batcher->SetBinOrder(1, 1);
        batcher->SetEvents(static_cast<IMaterialBatcherEvents*>(&g_RoomBatcherSink));
    }

    // FUN_0041a6b0 -- flag down, flush every bin (so the sink sees each record), observer off.
    void RoomBatcherEnd()
    {
        IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
        if (batcher == nullptr)
            return;
        g_RoomBatchActive = 0;
        batcher->FlushAll(1);
        batcher->SetEvents(nullptr);
        batcher->SetBinOrder(1, -1);
    }

    // FUN_0041a6f0(room, object) -- tag the records queued from here on.
    void RoomBatcherTagObject(CRoomRuntime* room, CRoomObject* object)
    {
        IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
        if (batcher == nullptr)
            return;
        batcher->SetRecordTag(object);
        batcher->SetRecordTagContext(room);
    }

    // FUN_0041a720 -- untag.
    void RoomBatcherUntagObject()
    {
        IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
        if (batcher == nullptr)
            return;
        batcher->SetRecordTag(nullptr);
        batcher->SetRecordTagContext(nullptr);
    }

    // FUN_0044ae80 -- fog enable, scene ambient and the lights for one object.
    void ApplyObjectLighting(CRoomRuntime* room, CRoomObject* object)
    {
        // Room fog active is FUN_00454700.
        int const fog = (GFFogIsActive() && object->m_Fog != 0) ? 1 : 0;
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGENABLE, fog);

        // The override's 1/255 is DAT_005c89c8.
        if (!object->IsVisible())
        {
            GFSetSceneAmbient(0.0f, 0.0f, 0.0f);
        }
        else
        {
            int const* override = object->GetAmbientOverride();
            if (override == nullptr)
            {
                GFSetSceneAmbient(room->m_FrameAmbient.r, room->m_FrameAmbient.g,
                                  room->m_FrameAmbient.b);
            }
            else
            {
                const double INV255 = 1.0 / 255.0;
                GFSetSceneAmbient((float)((double)override[0] * INV255),
                                  (float)((double)override[1] * INV255),
                                  (float)((double)override[2] * INV255));
            }
        }

        // Lit objects take the best four frame lights of their group (FUN_005572b0), unlit ones
        // clear the light list (thunk FUN_004101e0).
        if (object->m_Lit != 0)
        {
            const InstanceIndex instance = object->GetEngineInstance();
            GFLightsApplyNearest(room->m_FrameLights, room->m_FrameLightCount, instance,
                                 object->m_LightGroup, room->m_Camera);
            return;
        }
        EngineLightClearRegisteredList();
    }

    void DACOM_API CRoomBatcherSink::BeginRecord(void* /*Material*/, void* object, void* room)
    {
        // LAB_0041a640. The record's two tags: the object and its room.
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGENABLE, 0);
        if (object != nullptr)
            ApplyObjectLighting(static_cast<CRoomRuntime*>(room),
                                static_cast<CRoomObject*>(object));
    }

    // FUN_00558000 is DrawFlashlightFlares (flash_light.cpp).

    // The FUN_0044b570 layer walk: every object of Room in DAT_00679a10 order whose layer byte
    // is Layer.
    template <typename FVisitType>
    void ForEachRoomObjectInLayer(CRoomRuntime* room, unsigned char layer, FVisitType visit)
    {
        std::list<CRoomObject*>::iterator it = g_RoomObjects.begin();
        for (; it != g_RoomObjects.end(); ++it)
        {
            CRoomObject* object = *it;
            if (object->m_Owner != room)
                continue;
            if (object->m_Layer != layer)
                continue;
            visit(object);
        }
    }
}

void CRoomRuntime::DrawObject(CRoomObject* object)
{
    // FUN_0044af60.
    const InstanceIndex instance = object->GetEngineInstance();
    if (instance == ROOM_OBJECT_NO_INSTANCE)
        return;

    ApplyObjectLighting(this, object);

    // The glare light is RoomData +0x10c; appearance slot 6, otherwise slot 7(0).
    RoomData* data = m_Room;
    if (RtcSlider::IsEnabled("shadow_glare") && data->m_GlareLight)
    {
        // Engine slot 36 (+0x90): the instance position.
        const Vector* instancePos = DALib::g_Engine->GetInstancePosition(instance);
        Vector pos = {instancePos->x, instancePos->y, instancePos->z};
        Vector direction;
        if (data->m_GlareLightWorldSpaceDir)
        {
            // +0x10d: the world-space direction (+0x11c) as it is.
            direction = data->m_GlareLightDirection;
        }
        else
        {
            // FUN_00423b60(out, instance position, light position +0x110), FUN_0041a390.
            direction.x = pos.x - data->m_GlareLightPosition.x;
            direction.y = pos.y - data->m_GlareLightPosition.y;
            direction.z = pos.z - data->m_GlareLightPosition.z;
            RoomVec3Normalize(&direction);
        }
        float color[3] = {data->m_GlareLightColor.x, data->m_GlareLightColor.y,
                          data->m_GlareLightColor.z};
        IFLAppearance* appearance = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance,
                                          reinterpret_cast<void**>(&appearance)) >= 0)
            appearance->SetDirectionalLight(&direction.x, color);
        // FUN_00526a20: release and clear.
        if (appearance != nullptr)
            appearance->Release();
    }
    else
    {
        IFLAppearance* appearance = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance,
                                          reinterpret_cast<void**>(&appearance)) >= 0)
            appearance->SetDirectionalLightEnabled(0);
        if (appearance != nullptr)
            appearance->Release();
    }

    int const mode = object->m_RenderMode;
    if (mode == ROOM_RENDER_MESH)
    {
        // Perf slot 0 is FUN_005b3510(0), compared with DAT_005c7474 (0.0f); appearance slot 8,
        // then slot 3.
        void* envValue = nullptr;
        if (object->m_EnvMap != 0 && GetPerfOptionSlot(PERF_SLOT_USE_ENVIRONMENT_MAPS) > 0.0f)
        {
            IFLAppearance* appearance = nullptr;
            bool haveEnv = false;
            if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance,
                                              reinterpret_cast<void**>(&appearance)) >= 0)
            {
                haveEnv = appearance->GetOverrideMaterial(4, &envValue) >= 0;
                appearance->Release();
                appearance = nullptr;
                if (haveEnv)
                {
                    const InstanceIndex envInstance = object->GetEngineInstance();
                    if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance,
                                                      reinterpret_cast<void**>(&appearance)) >= 0)
                    {
                        appearance->SetInstanceValue((int)envInstance,
                                          const_cast<char*>("envmapbasic"));
                    }
                    if (appearance != nullptr)
                        appearance->Release();
                }
            }
        }
        // Renderer slot 7.
        DALib::g_Renderer->RenderInstance(m_Camera, instance, 1.0f, DRAW_PICK_SWITCH, nullptr, envValue);
    }
    else if (mode == ROOM_RENDER_STARSPHERE)
    {
        // Appearance slot 10; the QI result is tested for exactly 0 here.
        IFLAppearance* appearance = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance,
                                          reinterpret_cast<void**>(&appearance)) == 0)
            appearance->DrawStarsphere(m_Camera, instance);
        if (appearance != nullptr)
            appearance->Release();
    }
    else if (mode == ROOM_RENDER_BACKDROP)
    {
        // Appearance slot 9.
        IFLAppearance* appearance = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance,
                                          reinterpret_cast<void**>(&appearance)) == 0)
            appearance->DrawBackdrop(m_Camera, instance);
        if (appearance != nullptr)
            appearance->Release();
    }
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Invalid render type %d\n", g_RoomControlCpp,
              0x6d1, mode);
    }

    // Appearance slot 7(0) again.
    IFLAppearance* appearance = nullptr;
    if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance,
                                      reinterpret_cast<void**>(&appearance)) >= 0)
        appearance->SetDirectionalLightEnabled(0);
    if (appearance != nullptr)
        appearance->Release();
}

void CRoomRuntime::DrawShadow(unsigned long a, float b, unsigned char flag)
{
    // FUN_0044b370. The shadow light is RoomData +0xe4.
    if (GetGameOption(GAME_OPT_SHADOWS) == 0)
        return;
    if (!RtcSlider::IsEnabled("shadow_glare"))
        return;
    if (!m_Room->m_ShadowLight)
        return;
    IFLAppearance* appearance = nullptr;
    if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance,
                                      reinterpret_cast<void**>(&appearance)) >= 0)
    {
        // Appearance slot 12 with bFlag, else slot 11.
        unsigned long pair[2] = {a, BitCast<unsigned long>(b)};
        if (flag != 0)
            appearance->DrawFixedShadows(m_Camera, pair, reinterpret_cast<void*>(1),
                               reinterpret_cast<void*>((intptr_t)(-1)));
        else
            appearance->DrawFadingShadows(m_Camera, pair, reinterpret_cast<void*>(1),
                               reinterpret_cast<void*>((intptr_t)(-1)));
    }
    if (appearance != nullptr)
        appearance->Release();
}

void CRoomRuntime::LightObject(CRoomObject* object)
{
    // FUN_0044ae80 (the body is ApplyObjectLighting above).
    ApplyObjectLighting(this, object);
}

void CRoomRuntime::Draw()
{
    // FUN_0044b570.
    RoomBatcherBegin();

    // The camera is applied through FUN_00422950.
    Win3DSetViewport(m_Camera, g_RoomControlCpp, 0x748);
    Win3DApplyCamera(m_Camera);
    Win3DSetDepthFunc(2);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);

    CollectLights(m_Camera);
    GFFogApply(); // FUN_00454760

    // The layer set's compare FUN_0044c520 is signed, so negative background layers precede
    // layer 0 in all three draw passes.
    std::set<signed char> layers;
    std::list<CRoomObject*>::iterator it = g_RoomObjects.begin();
    for (; it != g_RoomObjects.end(); ++it)
    {
        if ((*it)->m_Owner == this)
            layers.insert((signed char)(*it)->m_Layer);
    }

    // Slot 7, each object tagged into the batcher records.
    std::set<signed char>::iterator layerIt = layers.begin();
    for (; layerIt != layers.end(); ++layerIt)
    {
        ForEachRoomObjectInLayer(this, (unsigned char)(*layerIt), [this](CRoomObject* object) {
            RoomBatcherTagObject(this, object);
            object->DrawOpaque(m_Camera);
            RoomBatcherUntagObject();
        });
    }
    RoomBatcherEnd();

    // Slot 8.
    for (layerIt = layers.begin(); layerIt != layers.end(); ++layerIt)
    {
        ForEachRoomObjectInLayer(this, (unsigned char)(*layerIt), [this](CRoomObject* object) {
            object->DrawTranslucent(m_Camera);
        });
    }

    // FUN_00558000.
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0 && GetGameOption(GAME_OPT_FLASHLIGHTS) > 0)
        DrawFlashlightFlares(m_Flashlights, m_FlashlightCount, m_Camera);

    // The same states again; FUN_00556f20 ambient, thunk FUN_004101e0.
    Win3DSetDepthFunc(2);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    GFSetSceneAmbient(1.0f, 1.0f, 1.0f);
    EngineLightClearRegisteredList();

    IRenderPipeline* pipe = DALib::g_Pipeline;
    int savedDither = 0;
    pipe->GetRenderState(D3DRS_DITHERENABLE, &savedDither);
    pipe->SetRenderState(D3DRS_DITHERENABLE, 0);

    // Alchemy slots 29 / 30; object slot 9 per layer.
    if (DALib::g_Alchemy->BeginDraw() >= 0)
    {
        for (layerIt = layers.begin(); layerIt != layers.end(); ++layerIt)
        {
            ForEachRoomObjectInLayer(this, (unsigned char)(*layerIt), [this](CRoomObject* object) {
                object->DrawEffects(m_Camera);
            });
        }
        g_GFScriptManager.DrawEffects(this, m_Camera); // FUN_00456740
        DALib::g_Alchemy->EndDraw();
    }

    pipe->SetRenderState(D3DRS_DITHERENABLE, savedDither);
}
