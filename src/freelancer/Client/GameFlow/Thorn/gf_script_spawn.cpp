// Entity spawning for a Thorn script: GFScript::Spawn and the per-entity factories it switches
// to, each building the concrete Thorn object (camera, compound, deformable, light, marker,
// particle system, scene, sound) from the script frame, the owning script and the entity
// snapshot.
//
// Retail: freelancer.exe, Client\Gf\Script.cpp.

#include "GameFlow/Thorn/gf_script.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Common/Csys.h"
#include "Common/Fuse.h"   // PetalInterfaceDatabase::get_category
#include "Common/Goods.h"   // ThornGetUser*, ThornGetRenderType, RoomData, SetpointProperties
#include "Common/CmnMisc.h"    // malloc_strcpy
#include "Common/NewCharDB.h" // RtcSlider::is_enabled
#include "DACOM/DACOM.h"
#include "GameFlow/gf_character_object.h"
#include "GameFlow/gf_object_ship.h"
#include "GameFlow/Thorn/gf_thorn_camera.h"
#include "GameFlow/Thorn/gf_thorn_component.h"
#include "GameFlow/Thorn/gf_thorn_compound.h"
#include "GameFlow/Thorn/gf_thorn_deformable.h"
#include "GameFlow/Thorn/gf_thorn_light.h"
#include "GameFlow/Thorn/gf_thorn_marker.h"
#include "GameFlow/Thorn/gf_thorn_psys.h"
#include "GameFlow/Thorn/gf_thorn_scene.h"
#include "GameFlow/Thorn/gf_thorn_sound.h"
#include "NeuroNet/nn_arrival_text.h"
#include "GameFlow/object_prop.h"
#include "GameFlow/room_control.h"
#include "Thorn/Thorn.h"
#include "Port/TextOrEmpty.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    // 0x005cc32c -- the file name every FDUMP of this unit passes.
    char const* const g_ScriptFile = "E:\\FL\\Scratch\\Source\\Client\\Gf\\Script.cpp";

    ThornEntitySnap const* EntitySnap(IScriptEngine* engine, int index)
    {
        return static_cast<ThornEntitySnap const*>(engine->GetEntityDesc(index));
    }

    // The geo facet (+0x0c) slots 3 / 4: retail hands them the snapshot's / a local's floats
    // directly.
    void SetGeoPose(CThornComponent* object, Vector const* pos, Matrix const* orient)
    {
        object->SetPosition(pos);
        object->SetOrientation(orient);
    }

}

// FUN_0044ed90. A "priority" the RtcSlider does not enable skips the entity (its entry stays
// null). The initial writes in the last pass are skipped for a background sound (slot 22) and
// for a reference entity.
void GFScript::Spawn()
{
    int const count = (int)m_Engine->GetEntityCount();
    m_Spawned = new CThornComponent*[count];
    m_SpawnedCount = count;
    int index = 0;
    for (index = 0; index < count; ++index)
        m_Spawned[index] = nullptr;

    CThornComponent* lastScene = nullptr;
    for (index = 0; index < count; ++index)
    {
        ThornEntitySnap const* const snap = EntitySnap(m_Engine, index);
        unsigned char const reference = (unsigned char)(snap->flags & 1);
        unsigned char const flagBit1 = (unsigned char)((snap->flags >> 1) & 1);
        unsigned char const flagBit2 = (unsigned char)((snap->flags >> 2) & 1);
        unsigned char fog = 1;
        if (ThornGetUserString(m_Engine, index, "nofog") != nullptr)
            fog = 0;
        unsigned char runningLights = 0;
        if (ThornGetUserString(m_Engine, index, "running_lights") != nullptr)
            runningLights = 1;
        char const* const priorityName = ThornGetUserString(m_Engine, index, "priority");
        if (priorityName != nullptr && !RtcSlider::IsEnabled(priorityName))
            continue;

        CThornComponent* object = nullptr;
        switch (snap->type)
        {
        case THORN_ENTITY_SCENE:
        {
            // FUN_0045b430.
            float textStart = 0.0f;
            int textString = 0;
            bool const hasStart = ThornGetUserFloat(m_Engine, index, "TextStart", &textStart);
            bool const hasString = ThornGetUserInt(m_Engine, index, "TextString", &textString);
            if (hasStart && hasString)
                NNArrivalTextShowRaw(textStart, (uintptr_t)textString);
            // The scene's "priority" (read again) is the script's.
            char const* const scenePriority = ThornGetUserString(m_Engine, index, "priority");
            if (scenePriority != nullptr)
                m_Priority = MsvcrtAtoi(scenePriority);
            object = SpawnScene(snap);
            lastScene = object; // null or not
            break;
        }
        case THORN_ENTITY_MARKER:
            object = SpawnMarker(snap);
            break;
        case THORN_ENTITY_SOUND:
            if (reference != 0)
                object = SpawnSoundReference(snap);
            else if (_stricmp(snap->templateName, "PlayerShipSound") != 0)
                object = SpawnSound(index, snap);
            else
                object = SpawnPlayerEngineSound(snap);
            break;
        case THORN_ENTITY_DEFORMABLE:
            object = SpawnDeformable(index, snap);
            break;
        case THORN_ENTITY_COMPOUND:
            object = SpawnCompound(index, snap);
            break;
        case THORN_ENTITY_MONITOR:
            object = SpawnMonitor(snap);
            break;
        case THORN_ENTITY_CAMERA:
            object = reference != 0 ? SpawnCameraReference(snap) : SpawnCamera(snap);
            break;
        case THORN_ENTITY_LIGHT:
            object = reference != 0 ? SpawnLightReference(snap) : SpawnLight(snap);
            break;
        case THORN_ENTITY_PSYS:
        {
            // Without a "priority" the "script_particles" slider decides.
            if (priorityName == nullptr && !RtcSlider::IsEnabled("script_particles"))
                break;
            char const* const templateObject = snap->templateName;
            if (_stricmp(templateObject, "PlayerShipEngines") == 0)
            {
                object = SpawnPlayerEnginePsys(snap);
                break;
            }
            // "PlayerShipHover" only while the Gf ship exists.
            if (_stricmp(templateObject, "PlayerShipHover") == 0 && GFObjectShip() == nullptr)
                break;
            object = SpawnPsys(snap);
            break;
        }
        default:
            // 8 (hardpoint), 10, 11, 12 and anything else: no object.
            break;
        }

        if (object != nullptr)
            object->SetFlags(flagBit1, flagBit2, fog, runningLights); // slot 20
        m_Spawned[index] = object;
    }

    for (index = 0; index < count; ++index)
    {
        if (m_Spawned[index] == nullptr)
            continue;
        m_Spawned[index]->SetScene(lastScene);         // slot 19
        m_Spawned[index]->SetSpawnTable(m_Spawned, count); // slot 15
    }

    for (index = 0; index < count; ++index)
    {
        if (m_Spawned[index] == nullptr)
            continue;
        m_Engine->AttachEntity(index, static_cast<ICompoundControl*>(m_Spawned[index]));
        m_Spawned[index]->m_EntityIndex = index;
    }

    for (index = 0; index < count; ++index)
    {
        CThornComponent* const object = m_Spawned[index];
        if (object == nullptr)
            continue;
        ThornEntitySnap const* const snap = EntitySnap(m_Engine, index);
        unsigned char const reference = (unsigned char)(snap->flags & 1);
        if (object->IsBackgroundSound() || reference != 0)
            continue;

        int const type = snap->type;
        if (type == THORN_ENTITY_CAMERA)
        {
            object->SetFov(&snap->fovh);       // camera facet slot 3
            object->SetNear(&snap->nearPlane); // slot 6
            object->SetFar(&snap->farPlane);   // slot 7
        }
        else if (type == THORN_ENTITY_SOUND)
        {
            object->SetAudioProps(snap->audio, -1); // sound facet slot 9
        }

        if (m_ApplySpatial != 0)
        {
            if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE ||
                type == THORN_ENTITY_CAMERA || type == THORN_ENTITY_SOUND || type == THORN_ENTITY_PSYS)
            {
                SetGeoPose(object, &snap->pos, &snap->orient);
            }
            if (type == THORN_ENTITY_DEFORMABLE)
                object->SetFloorHeight(snap->floorHeight); // identity slot 5
        }

        if (type == THORN_ENTITY_MARKER)
        {
            ApplySpecialMarker(snap, object);
        }
        else if (type == THORN_ENTITY_CAMERA)
        {
            float cameraProps[4];
            cameraProps[0] = snap->fovh;
            cameraProps[1] = snap->nearPlane;
            cameraProps[2] = snap->farPlane;
            cameraProps[3] = snap->aspect;
            ApplySpecialCamera(snap, object, cameraProps);
        }
    }
}

// FUN_0044d630 -- operator new(0x78), Thorn_Scene ctor FUN_00454390. Retail's index argument is
// not read.
CThornComponent* GFScript::SpawnScene(ThornEntitySnap const* snap)
{
    return new CThornScene(m_Frame, this, snap);
}

// FUN_0044d6a0. A marker named "special/<segment>" is moved to the room's setpoint the script's
// own name maps to with that segment, in the script frame. "special/p" also hands the player
// character (FUN_00449cd0) the local height (RoomObject slot 3).
void GFScript::ApplySpecialMarker(ThornEntitySnap const* snap, CThornComponent* obj)
{
    char const* const entityName = snap->name;
    size_t const prefixLength = strlen("special/");
    if (_strnicmp(entityName, "special/", prefixLength) != 0)
        return;
    char const* const segment = entityName + prefixLength;

    SetpointProperties props;
    props.ExtractFromName(m_Name);
    props.SetSegment(segment);
    char const* const mapped = props.CombineToName();
    SetpointInfo const* const info =
        GetRoomRuntimeRoomData(m_Room)->FindSetpointGeneric(mapped, m_ScriptFile);
    if (info == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Generic script %s applied on trigger %s uses special marker %s "
              "mapping to %s which not exist in setpoint layer\n",
              g_ScriptFile, 0x80, m_ScriptFile, m_Name, entityName, mapped);
        return;
    }

    Csys const local = m_Frame.TransToFrame(info->m_Frame);
    SetGeoPose(obj, &local.m_Pos, &local.m_Orient);
    if (_stricmp(entityName, "special/p") != 0)
        return;
    CCharacterObject* const player = m_Room->PlayerCharacter();
    if (player != nullptr)
        player->SetFloorHeight(local.m_Pos.y);
}

// FUN_0044d810. Thorn_Marker is operator new(0x9c), Thorn_MarkerReference 0x70. A reference
// with no created marker of that name becomes a Thorn_Marker at the room setpoint of that name,
// or at the snapshot when the room has none.
CThornComponent* GFScript::SpawnMarker(ThornEntitySnap const* snap)
{
    if ((snap->flags & 1) == 0)
    {
        CThornMarker* const marker = new CThornMarker(m_Frame, this, snap);
        SetGeoPose(marker, &snap->pos, &snap->orient);
        return marker;
    }

    CThornComponent* const found = g_GFScriptManager.FindCreatedEntity(THORN_ENTITY_MARKER, snap->name);
    if (found != nullptr)
    {
        CThornMarkerReference* const reference = new CThornMarkerReference(m_Frame, this, snap);
        reference->m_Target = found;
        return reference;
    }

    CThornMarker* const marker = new CThornMarker(m_Frame, this, snap);
    SetpointInfo const* const info =
        GetRoomRuntimeRoomData(m_Room)->FindSetpoint(snap->name, m_ScriptFile);
    if (info != nullptr)
    {
        Csys const local = m_Frame.TransToFrame(info->m_Frame);
        SetGeoPose(marker, &local.m_Pos, &local.m_Orient);
    }
    else
    {
        SetGeoPose(marker, &snap->pos, &snap->orient);
    }
    return marker;
}

// FUN_0044d9b0 -- a MONITOR: operator new(0x70) Thorn_Camera on the room camera (Room +0x500),
// allowed to become the active camera (FUN_00450830 with 1).
CThornComponent* GFScript::SpawnMonitor(ThornEntitySnap const* snap)
{
    if ((snap->flags & 1) != 0)
        return nullptr;
    CThornCamera* const camera = new CThornCamera(m_Frame, this, snap);
    camera->Register(GetRoomRuntimeRoomCamera(m_Room), m_Priority, 1);
    return camera;
}

// FUN_0044da40. A camera named "camera/<segment>" is moved to the room camera the script's own
// name maps to with that segment, in the script frame, and takes CameraProps' fov / near / far.
void GFScript::ApplySpecialCamera(ThornEntitySnap const* snap, CThornComponent* obj,
                                   float const* cameraProps4)
{
    char const* const entityName = snap->name;
    size_t const prefixLength = strlen("camera/");
    if (_strnicmp(entityName, "camera/", prefixLength) != 0)
        return;
    char const* const segment = entityName + prefixLength;

    SetpointProperties props;
    props.ExtractFromName(m_Name);
    props.SetSegment(segment);
    char const* const mapped = props.CombineToName();
    RoomCameraInfo const* const info =
        GetRoomRuntimeRoomData(m_Room)->FindCameraGeneric(mapped, m_ScriptFile);
    if (info == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Cannot find remapped special camera %s implied by special "
              "camera name %s and character hardpoint name %s\n",
              g_ScriptFile, 0x121, mapped, entityName, m_Name);
        return;
    }

    Csys const local = m_Frame.TransToFrame(info->m_Frame);
    SetGeoPose(obj, &local.m_Pos, &local.m_Orient);
    obj->SetFov(&cameraProps4[0]);
    obj->SetNear(&cameraProps4[1]);
    obj->SetFar(&cameraProps4[2]);
}

// FUN_0044dba0 -- operator new(0x70) Thorn_Camera, never the active one by itself (FUN_00450830
// with 0).
CThornComponent* GFScript::SpawnCamera(ThornEntitySnap const* snap)
{
    CThornCamera* const camera = new CThornCamera(m_Frame, this, snap);
    camera->Register(GetRoomRuntimeRoomCamera(m_Room), m_Priority, 0);
    return camera;
}

// FUN_0044dc20. Without a created camera of that name, the room camera of that name becomes a
// Thorn_Camera posed at its frame as it is (no script-frame transform); neither gives a
// Thorn_CameraReference with no target.
CThornComponent* GFScript::SpawnCameraReference(ThornEntitySnap const* snap)
{
    CThornComponent* const found = g_GFScriptManager.FindCreatedEntity(THORN_ENTITY_CAMERA, snap->name);
    if (found != nullptr)
    {
        CThornCameraReference* const reference = new CThornCameraReference(m_Frame, this, snap);
        reference->m_Target = found;
        return reference;
    }

    RoomCameraInfo const* const info =
        GetRoomRuntimeRoomData(m_Room)->FindCamera(snap->name, m_ScriptFile);
    if (info == nullptr)
    {
        CThornCameraReference* const reference = new CThornCameraReference(m_Frame, this, snap);
        reference->m_Target = nullptr;
        return reference;
    }

    CThornCamera* const camera = new CThornCamera(m_Frame, this, snap);
    camera->Register(GetRoomRuntimeRoomCamera(m_Room), m_Priority, 0);
    // The three floats are read before the calls.
    float fov;
    float nearValue;
    float farValue;
    fov = snap->fovh;
    nearValue = snap->nearPlane;
    farValue = snap->farPlane;
    SetGeoPose(camera, &info->m_Frame.m_Pos, &info->m_Frame.m_Orient);
    camera->SetFov(&fov);
    camera->SetNear(&nearValue);
    camera->SetFar(&farValue);
    return camera;
}

// FUN_0044dd80. operator new(0x190) Thorn_Compound; SetInstance is FUN_00451330.
CThornComponent* GFScript::SpawnCompound(int index, ThornEntitySnap const* snap)
{
    int const petalCategory =
        PetalInterfaceDatabase::GetCategory(ThornGetUserString(m_Engine, index, "category"));
    if (petalCategory == 1 && _stricmp(snap->templateName, "PlayerShip") == 0 &&
        GFObjectShip() == nullptr)
    {
        return nullptr;
    }

    CRoomObject* object = nullptr;
    long instance = -1;
    void* animScript = nullptr;
    Csys offset;
    // Retail's stack slot for the category is not initialized by FUN_0044e430 when a reference
    // prop is missing; the port starts it at the ctor's default.
    int category = -1;
    unsigned char useScene = 0;
    ResolveCompoundTarget(index, &object, &instance, &animScript, &offset, &category, &useScene);

    CThornCompound* const compound = new CThornCompound(m_Frame, offset, this, snap);
    compound->m_Object = object;
    compound->SetInstance(instance);
    compound->m_AnimScript = animScript;
    compound->m_Category = category;
    compound->m_UseScene = useScene;
    if (object == nullptr)
        return compound;

    object->m_LightGroup = snap->ltGrp;
    object->m_Layer = snap->srtGrp;
    object->m_RenderMode = (int)(
        ThornGetRenderType(reinterpret_cast<ThornEntity const*>(snap), m_ScriptFile));
    return compound;
}

// FUN_0044ded0. operator new(0x9f8) Thorn_Deformable. When no character resolves, retail leaks
// the actor copy (it jumps past the free). GetCharacterCsys is FUN_00452e40, GetDeformInstance
// FUN_00452eb0.
CThornComponent* GFScript::SpawnDeformable(int index, ThornEntitySnap const* snap)
{
    if ((snap->flags & 1) != 0)
        return nullptr;

    char* actor = nullptr;
    char const* const actorValue = ThornGetUserString(m_Engine, index, "Actor");
    if (actorValue != nullptr)
    {
        actor = _strdup(actorValue);
        _strlwr(actor);
    }

    CCharacterObject* const character = ResolveCharacter(snap, actor);
    if (character == nullptr)
        return nullptr;

    CThornDeformable* const deformable = new CThornDeformable(m_Frame, this, snap);
    deformable->m_Character = character;
    character->m_LightGroup = snap->ltGrp;
    character->m_Layer = snap->srtGrp;
    character->m_RenderMode = ROOM_RENDER_MESH;
    MallocStrcpy(&deformable->m_ActorName, snap->name);
    if (actor == nullptr)
        return deformable;

    if (_stricmp(actor, "player") == 0)
    {
        m_PlayerActor = 1;
        m_PlayerCharacter = character;
        m_PlayerCsys = deformable->GetCharacterCsys();
        m_PlayerFloorHeight = character->GetFloorHeight();
        m_PlayerDeformInstance = deformable->GetDeformInstance();
    }
    free(actor);
    return deformable;
}

// FUN_0044e030. operator new(0xd8) Thorn_Sound. A "VoiceProfile" template is a voice line: the
// prefix and one separator are cut off. BindTemplate is FUN_00456ff0, SetSpeaker FUN_004572b0
// (called with a null speaker too), SetSpatial FUN_004572d0.
CThornComponent* GFScript::SpawnSound(int index, ThornEntitySnap const* snap)
{
    if ((snap->flags & 1) != 0)
        return nullptr;

    CThornSound* const sound = new CThornSound(m_Frame, this, snap);
    unsigned char const spatial = (unsigned char)((snap->flags >> 1) & 1);
    char const* templateObject = snap->templateName;
    unsigned char voice = 0;
    size_t const prefixLength = strlen("VoiceProfile");
    if (_strnicmp(templateObject, "VoiceProfile", prefixLength) == 0)
    {
        voice = 1;
        templateObject += prefixLength + 1;
    }
    sound->BindTemplate(templateObject, voice);
    if (voice != 0)
    {
        char const* const speaker = ThornGetUserString(m_Engine, index, "speaker");
        if (speaker == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Voice profile sound %s in script %s needs a speaker property",
                  g_ScriptFile, 0x21f, snap->templateName, m_ScriptFile);
        }
        sound->SetSpeaker(speaker);
    }
    sound->m_UseScriptFade = m_SoundsUseFade;
    sound->SetSpatial(spatial);
    return sound;
}

// FUN_0044e180 -- operator new(0x70) Thorn_PlayerEngineSound.
CThornComponent* GFScript::SpawnPlayerEngineSound(ThornEntitySnap const* snap)
{
    return new CThornPlayerEngineSound(m_Frame, this, snap);
}

// FUN_0044e1f0 -- operator new(0x70) Thorn_SoundReference.
CThornComponent* GFScript::SpawnSoundReference(ThornEntitySnap const* snap)
{
    return new CThornSoundReference(m_Frame, this, snap);
}

// FUN_0044e260 -- operator new(0xa4) Thorn_Light (no reference check).
CThornComponent* GFScript::SpawnLight(ThornEntitySnap const* snap)
{
    return new CThornLight(m_Frame, this, snap);
}

// FUN_0044e2d0 -- operator new(0x70) Thorn_LightReference.
CThornComponent* GFScript::SpawnLightReference(ThornEntitySnap const* snap)
{
    return new CThornLightReference(m_Frame, this, snap);
}

// FUN_0044e340 -- operator new(0xac) Thorn_Psys bound to the [m_VisEffect] its template names
// (FUN_00453e60).
CThornComponent* GFScript::SpawnPsys(ThornEntitySnap const* snap)
{
    if ((snap->flags & 1) != 0)
        return nullptr;
    CThornPsys* const psys = new CThornPsys(m_Frame, this, snap);
    psys->BindVisEffect(snap->templateName);
    return psys;
}

// FUN_0044e3c0 -- operator new(0x70) Thorn_PlayerEnginePsys.
CThornComponent* GFScript::SpawnPlayerEnginePsys(ThornEntitySnap const* snap)
{
    return new CThornPlayerEnginePsys(m_Frame, this, snap);
}

// FUN_0044e430. The category is not written up front. A reference takes the room prop of that
// name (FUN_0044a2f0). Category 1 on the "PlayerShip" template takes the Gf ship and its
// "HpMount" offset (FUN_0043d940 / FUN_004478c0). Anything else creates a Gf::ObjectProp
// (operator new(0x80), FUN_00445f40), handed to the sequence unless m_PropsToRoom sends it to the
// room (FUN_0044a380).
void GFScript::ResolveCompoundTarget(int index, CRoomObject** outObject, long* outInstance,
                                      void** outAnimScript, Csys* outOffset, int* outCategory,
                                      unsigned char* outUseScene)
{
    *outObject = nullptr;
    *outInstance = -1;
    *outAnimScript = reinterpret_cast<void*>((intptr_t)(-1));
    outOffset->SetIdentity();
    *outUseScene = 0;

    ThornEntitySnap const* const snap = EntitySnap(m_Engine, index);
    if ((snap->flags & 1) != 0)
    {
        CObjectProp* const prop = m_Room->FindProp(snap->name);
        if (prop == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find referenced prop %s in the set layer",
                  g_ScriptFile, 0x2b4, snap->name);
            return;
        }
        *outObject = prop;
        *outInstance = prop->GetEngineInstance();
        *outAnimScript = reinterpret_cast<void*>((uintptr_t)prop->GetMainScript());
        *outCategory = 6;
        *outUseScene = 0;
        return;
    }

    *outCategory =
        PetalInterfaceDatabase::GetCategory(ThornGetUserString(m_Engine, index, "category"));
    if (*outCategory == 1 && _stricmp(snap->templateName, "PlayerShip") == 0)
    {
        CObjectShip* const ship = GFObjectShip();
        if (ship == nullptr)
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_ScriptFile, 0x2d8, "No player ship");
        // Retail goes on with a null ship.
        *outObject = ship;
        *outInstance = ship->GetEngineInstance();
        *outAnimScript = reinterpret_cast<void*>((intptr_t)(-1));
        const InstanceIndex shipInstance = ship->GetEngineInstance();
        *outOffset = GFShipMountOffset(ship->GetHardpointSummary(), "HpMount", shipInstance);
        return;
    }

    int const oldCategory = *outCategory;
    *outCategory = 6;
    *outUseScene = 1;
    ThornEntitySnap const* const propSnap = EntitySnap(m_Engine, index); // read again, as retail
    PropData data;
    data.templateObject = propSnap->templateName;
    data.name = propSnap->name;
    data.type = oldCategory;
    data.pos = propSnap->pos;
    data.orient = propSnap->orient;
    char const* const loadout = ThornGetUserString(m_Engine, index, "loadout");
    data.loadout = TextOrEmpty(loadout);

    CObjectProp* const prop = new CObjectProp(m_Room, data);
    *outObject = prop;
    *outInstance = prop->GetEngineInstance();
    *outAnimScript = reinterpret_cast<void*>((uintptr_t)prop->GetMainScript());
    *outUseScene = 1;
    if (m_PropsToRoom == 0)
        m_Sequence->AddProp(prop, data.name.c_str());
    else
        m_Room->AddProp(prop);
}

// FUN_0044e870. The player is FUN_00449cd0, a room role FUN_00449d50. Otherwise m_BindMode picks
// the sequence's characters (0), the mirror's first (1) or the mirror's of that actor (2); a
// miss falls to the sequence's, and still none creates one (FUN_00435b80). Every character found
// or made gets FUN_004454e0 with m_OwnScript.
CCharacterObject* GFScript::ResolveCharacter(ThornEntitySnap const* snap, char const* actor)
{
    CCharacterObject* character = nullptr;
    bool player = false;
    bool role = false;
    if (actor != nullptr)
    {
        if (_stricmp(actor, "player") == 0)
            player = true;
        if (_stricmp(actor, "bartender") == 0 || _stricmp(actor, "trader") == 0 ||
            _stricmp(actor, "shipdealer") == 0 || _stricmp(actor, "equipment") == 0)
        {
            role = true;
        }
    }

    if (player)
    {
        character = m_Room->PlayerCharacter();
        if (character == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_ScriptFile, 0x358,
                  "Player hardpoint is missing, so script cannot connect to the player.\n");
            return nullptr;
        }
        character->TakeOverForScript(m_OwnScript);
        return character;
    }
    if (role)
    {
        character = m_Room->FindCharacterByName(actor);
        if (character == nullptr)
            return nullptr;
        character->TakeOverForScript(m_OwnScript);
        return character;
    }

    if (m_BindMode == 1)
    {
        character = m_Mirror->First();
    }
    else if (m_BindMode == 2)
    {
        if (actor != nullptr)
            character = m_Mirror->Find(actor);
    }
    else if (m_BindMode != 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_ScriptFile, 0x382,
              "Invalid character binding method\n");
    }
    if (character == nullptr)
        character = m_Sequence->FindCharacter(actor);

    if (character == nullptr)
    {
        CharacterProperties props;
        GetCostumeDescriptions()->GetCostume(snap->templateName, props.m_Cost);
        Csys characterFrame;
        characterFrame.m_Pos = snap->pos;
        characterFrame.m_Orient = snap->orient;
        character = CreateCharacterObject(props, nullptr, -1, m_Room, 1, characterFrame);
        m_Sequence->AddCharacter(character, actor);
    }
    character->TakeOverForScript(m_OwnScript);
    return character;
}
