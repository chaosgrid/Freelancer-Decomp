// RoomData, the scene description of one room of a base.
//
// Reads a room's INI (cameras, setpoints, characters, ships, props, lights, hotspots) and its
// Thorn script. Also the room record templates and the FlashLightSet / FlashLightLine key reader.
// The Thorn script glue it reads rooms through is in ThornScript.cpp.
//
// Retail: Common.dll, Common\RoomData.cpp.

#include "Common/RoomData.h"
#include "Archetypes/GoodsInternal.h" // PATH_CHARS, MallocCopy
#include "Port/BitCast.h"
#include "Port/MsvcrtCompat.h"         // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "Core/MsvcrtAtof.h"      // MsvcrtAtof
#include "Thorn/Thorn.h"
#include "Common/Fuse.h"
#include "Common/PetalInterfaceDatabase.h"  // PetalInterfaceDatabase::get_category (prop categories)
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"    // SUBOBJ_ID_NONE, GetFileSysPath
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h" // RtcSlider::validate_setting (RoomData priority tokens)
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"
#include <d3d9types.h>   // D3DLIGHT_DIRECTIONAL (the light blob embeds a D3DLIGHT8)
#include "X86Math/X86Math.h"        // CI3DMathEngine::TransformMatrix (RoomData set_script lights)

#include <cmath>
#include <cstring>
#include <vector>

using CmnGoods::PATH_CHARS;
using CmnGoods::MallocCopy;

// Helpers local to this file.
namespace
{
    const char g_RoomDataSource[] = "E:\\FL\\Scratch\\Source\\Common\\RoomData.cpp";

    // The %s argument of read_Hotspot_block's zoom_in / zoom_out errors: retail pushes the
    // ADDRESS of INI_Reader::get_name (06263450), not its result, so the message prints that
    // function's code bytes. Retail bug kept: the port passes the code address of its own
    // INI_Reader::get_name the same way.
    char const* INIReaderGetNameCode()
    {
        char const* (INIReader::*method)() const = &INIReader::GetName;
        static_assert(sizeof(method) == sizeof(char const*),
                      "INIReader member pointer is a plain code address");
        char const* code = nullptr;
        std::memcpy(&code, &method, sizeof(code));
        return code;
    }

    // Shared body of RoomData::read_FlashLightSet_block (0x06276c00) and
    // read_FlashLightLine_block (0x06276df0), which differ only in the Mode they stamp and in
    // whether they accept the "numlights" key.
    void ReadFlashLightKeys(INIReader& reader, FlashLightSetInfo& set, bool acceptNumLights)
    {
        // 1.0f/255.0f, the .rdata float at 0639ac78.
        const float BYTE_TO_UNIT = 0.003921568859368563f;

        if (!reader.ReadValue())
            return;

        do
        {
            if (reader.IsValue("color"))
            {
                set.m_ColorR = reader.GetValueFloat(0);
                set.m_ColorG = reader.GetValueFloat(1);
                set.m_ColorB = reader.GetValueFloat(2);
            }
            else if (reader.IsValue("icolor"))
            {
                // Values 0 and 1 are rounded to float before the multiply; value 2 is still
                // the unrounded x87 result when its multiply runs (value_num).
                set.m_ColorR = reader.GetValueFloat(0) * BYTE_TO_UNIT;
                set.m_ColorG = reader.GetValueFloat(1) * BYTE_TO_UNIT;
                set.m_ColorB = (float)(reader.ValueNum(2) * (double)BYTE_TO_UNIT);
            }
            else if (reader.IsValue("scale"))
            {
                set.m_Scale = reader.GetValueFloat(0);   // +0x0c
            }
            else if (reader.IsValue("gap"))
            {
                set.m_Gap = reader.GetValueFloat(0);   // +0x10
            }
            else if (reader.IsValue("blink"))
            {
                set.m_Blink = reader.GetValueFloat(0);   // +0x14
            }
            else if (reader.IsValue("endpause"))
            {
                set.m_EndPause = reader.GetValueFloat(0);   // +0x18
            }
            else if (reader.IsValue("hardpoint"))
            {
                // Retail quirk: "hardpoint" and "setpoint" share ONE counter at +0xe20, so they
                // advance the same slot index. The 64-slot arrays are not bound-checked: a 65th
                // name runs on into the next bank, reproduced as is.
                MallocStrcpy(const_cast<char**>(&set.m_HardpointNames[set.m_NumLights]),
                              reader.GetValueString());
                set.m_NumLights += 1;
            }
            else if (reader.IsValue("setpoint"))
            {
                // m_SetpointNames at +0x120.
                MallocStrcpy(const_cast<char**>(&set.m_SetpointNames[set.m_NumLights]),
                              reader.GetValueString());
                set.m_NumLights += 1;
            }
            else if (acceptNumLights && reader.IsValue("numlights"))
            {
                // Line blocks only. +0xe24, truncated from the unrounded x87 value.
                set.m_NumLineLights = (long)reader.ValueNum(0);
            }
            // Retail's final else calls get_file_name and discards the result (a gutted
            // diagnostic).
        } while (reader.ReadValue());
    }
} // namespace

// Helpers local to this file.
namespace
{
    // The record allocators FUN_062783e0 (+0x134), FUN_06278640 (+0x144), FUN_062788b0
    // (+0x154), FUN_06278b30 (+0x164), FUN_06278e20 (+0x174), FUN_06279120 (+0x184),
    // FUN_06279400 (+0x194), FUN_06279670 (+0x1a4) and FUN_06279920 (+0x1b4) are one shape.
    template <class RecordType>
    RecordType* AppendRoomRecord(std::vector<RecordType*>& records)
    {
        RecordType* const record = new RecordType();
        records.push_back(record);
        return record;
    }

    // The per-vector purges ~RoomData runs after destroy() (FUN_06278300 +0x134, 062785e0
    // +0x144, 06278830 +0x154, 06278ac0 +0x164, 06278d30 +0x174, 06279020 +0x184, 06279310
    // +0x194, 062795d0 +0x1a4, 062798b0 +0x1b4).
    template <class RecordType>
    void PurgeRoomRecords(std::vector<RecordType*>& records)
    {
        size_t index = 0;
        for (; index < records.size(); ++index)
        {
            delete records[index];
            records[index] = nullptr;
        }
        records.clear();
    }

    // Identity frame at the origin, as FUN_0628b030(0,0,0) + FUN_062748a0 build at +0x1cc /
    // +0x1d8.
    void ResetRoomCamera(RoomCameraInfo& camera)
    {
        camera.m_Frame.m_Pos.x = 0.0f;
        camera.m_Frame.m_Pos.y = 0.0f;
        camera.m_Frame.m_Pos.z = 0.0f;
        MatrixSetIdentity(camera.m_Frame.m_Orient);
        camera.m_Fov = 35.0f;
        camera.m_NearPlane = 0.25f;
        camera.m_FarPlane = 1000000.0f;
    }
} // namespace

// 06274150. +0x08 is not written (see the header).
RoomData::RoomData()
{
    m_Music.Clear();
    m_Ambient.Clear();
    Clear();
}

// 06274300. The vectors are already empty after destroy(), so the purges find nothing, as in
// retail. Retail destroys the camera (+0x1c8) before the purges; the port leaves it to its
// member dtor (disjoint members).
RoomData::~RoomData()
{
    Destroy();
    PurgeRoomRecords(m_AmbientScripts);
    PurgeRoomRecords(m_FlashLightSets);
    PurgeRoomRecords(m_Hotspots);
    PurgeRoomRecords(m_ShipPlacements);
    PurgeRoomRecords(m_CharacterPlacements);
    PurgeRoomRecords(m_Setpoints);
    PurgeRoomRecords(m_Props);
    PurgeRoomRecords(m_Lights);
    PurgeRoomRecords(m_Cameras);
}

// Helpers local to this file.
namespace
{
    // 1/255 as the double at .rdata 0639a1b8.
    double const INV255_DOUBLE = 0.00392156862745098;

    // One channel of the scene entity's ambient colour: the dword read as a signed int.
    float AmbientChannel(unsigned int raw)
    {
        int const value = (int)raw;
        return (float)(value * INV255_DOUBLE);
    }

    // Shadow / glare blob direction turned by the entity's 3x3 through the 3DMathEngine (lazy
    // DAT_063fbbc0) and normalised. No zero-length test, as in retail. The x87 sum is kept in
    // double here.
    void TurnLightDirection(Csys const& frame, Vector const& blobDirection, Vector& out)
    {
        Vector turned;
        CI3DMathEngine* const math = Acquire3DMathEngine();
        math->TransformMatrix(turned, frame.m_Orient, blobDirection);
        double const lengthSq = (double)turned.x * turned.x +
                                (double)turned.y * turned.y +
                                (double)turned.z * turned.z;
        double const invLength = 1.0 / sqrt(lengthSq);
        out.x = (float)(turned.x * invLength);
        out.y = (float)(turned.y * invLength);
        out.z = (float)(turned.z * invLength);
    }
} // namespace

// 06274b40. Files every entity of the set script by type; add_set_script_Prop / _Camera /
// _Setpoint / _light are inlined in retail. Then one CharPlaceInfo per setpoint whose name
// follows the zs/zg convention.
void RoomData::ReadSetScript(char const* relPath)
{
    // No script -> nothing at all (not even the placement pass).
    IScriptEngine* engine = ThornScriptLoad(relPath);
    if (engine == nullptr)
        return;

    int const entityCount = (int)engine->GetEntityCount();
    int index = 0;
    for (index = 0; index < entityCount; ++index)
    {
        ThornEntity const* const entity = static_cast<ThornEntity const*>(engine->GetEntityDesc(index));
        Csys frame;
        CsysFromPosOrient(frame, entity->pos, entity->orient);
        char const* const templateObject = entity->templateName;
        char const* const name = entity->name;
        unsigned char const lightGroup = entity->ltGrp;
        signed char const layer = (signed char)entity->srtGrp;
        int const type = entity->type;
        unsigned const flags = (unsigned)entity->flags;
        unsigned long const renderType = ThornGetRenderType(entity, relPath);
        // Read for every entity before the type test.
        bool const lit = ((flags >> 2) & 1) != 0;
        bool const visible = ((flags >> 1) & 1) != 0;
        char const* const categoryName = ThornGetUserString(engine, index, "category");

        if (type == THORN_ENTITY_COMPOUND)
        {
            bool fog = true;
            if (ThornGetUserString(engine, index, "nofog") != nullptr)
                fog = false;
            bool roomMain = false;
            if (ThornGetUserString(engine, index, "hardpoint") != nullptr)
                roomMain = true;
            if (categoryName == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Entity %s in hardpoint script %s does not have a "
                      "category.\nIt might be incorrectly marked as a reference.",
                      g_RoomDataSource, 0x293, name, relPath);
                continue;
            }
            // Category 0 is the room's main prop as well.
            int const category = PetalInterfaceDatabase::GetCategory(categoryName);
            if (category == 0)
                roomMain = true;
            // "" is .rdata 063997b0.
            char const* loadout = ThornGetUserString(engine, index, "loadout");
            if (loadout == nullptr)
                loadout = "";
            // RtcSlider::validate_setting is 0x0627a710 (labelled AttachedEquipment::is_attached
            // by ICF).
            unsigned long priorityID = 0;
            char const* const priorityText = ThornGetUserString(engine, index, "priority");
            if (priorityText != nullptr)
            {
                RtcSlider::ValidateSetting(priorityText, relPath);
                priorityID = CreateID(priorityText);
            }
            bool runningLights = false;
            if (ThornGetUserString(engine, index, "running_lights") != nullptr)
                runningLights = true;
            AddSetScriptProp(templateObject, name, category, frame, visible, lit, fog, roomMain,
                                lightGroup, layer, renderType, loadout, priorityID,
                                runningLights);
        }
        else if (type == THORN_ENTITY_CAMERA)
        {
            // The camera (props at +0x44: fov, near, far) and a setpoint of the same name and
            // frame.
            AddSetScriptCamera(0, frame, name,
                                  static_cast<ThornCameraProperties const*>(&entity->camera));
            AddSetScriptSetpoint(0, frame, name, entity);
        }
        else if (type == THORN_ENTITY_LIGHT)
        {
            // The 0x90-byte light blob at +0x44. +0x0c direction, +0x20 the light's on flag,
            // +0x28 a D3DLIGHT8 (its type at +0x28, the diffuse colour at +0x2c).
            ThornLightProps const& blob = entity->light;
            Vector blobDirection;
            blobDirection.x = blob.direction.x;
            blobDirection.y = blob.direction.y;
            blobDirection.z = blob.direction.z;
            int const lightType = blob.type;
            Vector blobColor;
            blobColor.x = blob.diffuse[0];
            blobColor.y = blob.diffuse[1];
            blobColor.z = blob.diffuse[2];
            if (CallDacomStricmp(name, "LtShadowSource") == 0)
            {
                m_ShadowLight = true;
                if (lightType == D3DLIGHT_DIRECTIONAL)
                {
                    TurnLightDirection(frame, blobDirection, m_ShadowLightDirection);
                    m_ShadowLightWorldSpaceDir = true;
                }
                else
                {
                    m_ShadowLightPosition = frame.m_Pos;
                    m_ShadowLightWorldSpaceDir = false;
                }
                m_ShadowLightColor = blobColor;
            }
            else if (CallDacomStricmp(name, "LtGlareSource") == 0)
            {
                m_GlareLight = true;
                if (lightType == D3DLIGHT_DIRECTIONAL)
                {
                    TurnLightDirection(frame, blobDirection, m_GlareLightDirection);
                    m_GlareLightWorldSpaceDir = true;
                }
                else
                {
                    m_GlareLightPosition = frame.m_Pos;
                    m_GlareLightWorldSpaceDir = false;
                }
                m_GlareLightColor = blobColor;
            }
            else if (blob.on != 0)
            {
                AddSetScriptLight(0, frame, static_cast<ThornLightProperties const*>(&blob),
                                     lightGroup);
            }
        }
        else if (type == THORN_ENTITY_MARKER)
        {
            AddSetScriptSetpoint(0, frame, name, entity);
        }
        else if (type == THORN_ENTITY_SCENE)
        {
            // Three ints at the head of the scene blob (+0x44) into +0xd8..+0xe0.
            m_AmbientColor.x = AmbientChannel(entity->sceneBlob[0]);
            m_AmbientColor.y = AmbientChannel(entity->sceneBlob[1]);
            m_AmbientColor.z = AmbientChannel(entity->sceneBlob[2]);
        }
    }

    // Retail calls DAEngine_release_filesystem here, the same folded body.
    ThornScriptDestroy(&engine);

    // Every setpoint whose name follows the zs/zg convention gets a placement (FUN_06278e20).
    size_t setpointIndex = 0;
    for (setpointIndex = 0; setpointIndex < m_Setpoints.size(); ++setpointIndex)
    {
        SetpointInfo const* const setpoint = m_Setpoints[setpointIndex];
        if (!setpoint->m_Props.m_Valid)
            continue;
        CharPlaceInfo* const place = AppendRoomRecord(m_CharacterPlacements);
        MallocStrcpy(const_cast<char**>(&place->m_Name), setpoint->m_Name);
        place->m_Frame = setpoint->m_Frame;
        place->m_CharType = setpoint->m_Props.m_CharType;
        place->m_Posture = setpoint->m_Props.m_Posture;
        place->m_ZoneScript = setpoint->m_Props.m_ZoneScript;
    }
}

// 062770a0. An unopenable file is silently nothing; the headers are tested in retail order and
// an unknown header is passed over.
void RoomData::ReadFromINI(char const* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_Data);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return;

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Room") || reader.IsHeader("Room_Info"))
        {
            ReadRoomInfoBlock(&reader);
        }
        else if (reader.IsHeader("Cloud"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [Cloud] is obsolete in %s", g_RoomDataSource,
                  0x7fe, fullPath);
        }
        else if (reader.IsHeader("Room_Sound") || reader.IsHeader("Sound"))
        {
            ReadSoundBlock(&reader);
        }
        else if (reader.IsHeader("Fog"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: [Fog] is obsolete in %s, fog settings should be in scripts",
                  g_RoomDataSource, 0x807, fullPath);
        }
        else if (reader.IsHeader("Camera"))
        {
            ReadCameraBlock(&reader);
        }
        else if (reader.IsHeader("CharacterPlacement"))
        {
            ReadCharacterPlacementBlock(&reader);
        }
        else if (reader.IsHeader("GoodsCartPlacement"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [GoodsCartPlacement] is obsolete in %s",
                  g_RoomDataSource, 0x813, fullPath);
        }
        else if (reader.IsHeader("RepairRobotPlacement"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [RepairRobotPlacement] is obsolete in %s",
                  g_RoomDataSource, 0x817, fullPath);
        }
        else if (reader.IsHeader("GoodsPilePlacement"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [GoodsPilePlacement] is obsolete in %s",
                  g_RoomDataSource, 0x81b, fullPath);
        }
        else if (reader.IsHeader("ShipPlacement"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_RoomDataSource, 0x81f,
                  "[ShipPlacement] is obsolete");
        }
        else if (reader.IsHeader("PlayerShipPlacement"))
        {
            ReadPlayerShipPlacementBlock(&reader);
        }
        else if (reader.IsHeader("ForSaleShipPlacement"))
        {
            // Inlined in retail.
            ReadForSaleShipPlacementBlock(&reader);
        }
        else if (reader.IsHeader("MonitorPlacement"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_RoomDataSource, 0x82b,
                  "[MonitorPlacement] is obsolete");
        }
        else if (reader.IsHeader("Effect"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_RoomDataSource, 0x82f,
                  "[Effect] is obsolete");
        }
        else if (reader.IsHeader("AvailableShip"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_RoomDataSource, 0x833,
                  "[AvailableShip] is obsolete");
        }
        else if (reader.IsHeader("Hotspot"))
        {
            ReadHotspotBlock(&reader);
        }
        else if (reader.IsHeader("FlashlightSet"))
        {
            ReadFlashLightSetBlock(&reader);
        }
        else if (reader.IsHeader("FlashlightLine"))
        {
            ReadFlashLightLineBlock(&reader);
        }
        else if (reader.IsHeader("Billboard"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_RoomDataSource, 0x843,
                  "[Billboard] is obsolete");
        }
        else if (reader.IsHeader("Light"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_RoomDataSource, 0x847,
                  "[Light] is obsolete");
        }
        else if (reader.IsHeader("Lighting"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_RoomDataSource, 0x84b,
                  "[Lighting] is obsolete");
        }
    }
    reader.Close();
}

// 06277c50
void RoomData::Load()
{
    if (!m_Loaded)
        ReadFromINI(m_File);
    m_Loaded = true;
}

// 06275bb0. The camera's name pointer is zeroed WITHOUT a free (a name left by an earlier
// setup_Camera with no unsetup_Camera in between leaks, as in retail). The three debug names
// install a fixed pose (retail immediates); any other name takes the FIRST camera of +0x134
// with that name.
void RoomData::SetupCamera()
{
    m_Camera.m_Name = nullptr;
    ResetRoomCamera(m_Camera);

    if (m_CameraName == nullptr)
    {
        // The defaults are written once more.
        ResetRoomCamera(m_Camera);
        return;
    }

    if (CallDacomStricmp(m_CameraName, "debug_detailtest") == 0)
    {
        m_Camera.m_Frame.m_Pos.x = BitCast<float>(0xbf804189);
        m_Camera.m_Frame.m_Pos.y = BitCast<float>(0x3fb58106u);
        m_Camera.m_Frame.m_Pos.z = BitCast<float>(0x4033a5e3u);
        m_Camera.m_Frame.m_Orient.e[0][0] = BitCast<float>(0x3f7c28f6u);
        m_Camera.m_Frame.m_Orient.e[0][1] = BitCast<float>(0xbcfc5048);
        m_Camera.m_Frame.m_Orient.e[0][2] = BitCast<float>(0x3e2dab9fu);
        m_Camera.m_Frame.m_Orient.e[1][0] = BitCast<float>(0xbaaa64c3);
        m_Camera.m_Frame.m_Orient.e[1][1] = BitCast<float>(0x3f7b8bacu);
        m_Camera.m_Frame.m_Orient.e[1][2] = BitCast<float>(0x3e3dbf48u);
        m_Camera.m_Frame.m_Orient.e[2][0] = BitCast<float>(0xbe3089a0);
        m_Camera.m_Frame.m_Orient.e[2][1] = BitCast<float>(0xbe3b2fec);
        m_Camera.m_Frame.m_Orient.e[2][2] = BitCast<float>(0x3f77c84bu);
        m_Camera.m_Fov = 35.0f;
        m_Camera.m_NearPlane = 0.25f;
        m_Camera.m_FarPlane = 1000000.0f;
        return;
    }

    if (CallDacomStricmp(m_CameraName, "debug_straight_up") == 0)
    {
        m_Camera.m_Frame.m_Pos.x = 0.0f;
        m_Camera.m_Frame.m_Pos.y = 0.0f;
        m_Camera.m_Frame.m_Pos.z = 0.0f;
        m_Camera.m_Frame.m_Orient.e[0][0] = 1.0f;
        m_Camera.m_Frame.m_Orient.e[0][1] = 0.0f;
        m_Camera.m_Frame.m_Orient.e[0][2] = 0.0f;
        m_Camera.m_Frame.m_Orient.e[1][0] = 0.0f;
        m_Camera.m_Frame.m_Orient.e[1][1] = 0.0f;
        m_Camera.m_Frame.m_Orient.e[1][2] = -1.0f;
        m_Camera.m_Frame.m_Orient.e[2][0] = 0.0f;
        m_Camera.m_Frame.m_Orient.e[2][1] = 1.0f;
        m_Camera.m_Frame.m_Orient.e[2][2] = 0.0f;
        m_Camera.m_Fov = 35.0f;
        m_Camera.m_NearPlane = 0.25f;
        m_Camera.m_FarPlane = 1000000.0f;
        return;
    }

    if (CallDacomStricmp(m_CameraName, "debug_anim") == 0)
    {
        // FUN_06275ee0 builds the 3x3 from three COLUMN vectors.
        m_Camera.m_Frame.m_Pos.x = BitCast<float>(0xc0343958);
        m_Camera.m_Frame.m_Pos.y = BitCast<float>(0x3f9851ecu);
        m_Camera.m_Frame.m_Pos.z = BitCast<float>(0x409ff7cfu);
        m_Camera.m_Frame.m_Orient.e[0][0] = BitCast<float>(0x3d252157u);
        m_Camera.m_Frame.m_Orient.e[1][0] = BitCast<float>(0xbdd2dcb1);
        m_Camera.m_Frame.m_Orient.e[2][0] = BitCast<float>(0xbf7e6e44);
        m_Camera.m_Frame.m_Orient.e[0][1] = BitCast<float>(0xbe333db0);
        m_Camera.m_Frame.m_Orient.e[1][1] = BitCast<float>(0x3f7a8390u);
        m_Camera.m_Frame.m_Orient.e[2][1] = BitCast<float>(0xbdde2ac3);
        m_Camera.m_Frame.m_Orient.e[0][2] = BitCast<float>(0x3f7bd662u);
        m_Camera.m_Frame.m_Orient.e[1][2] = BitCast<float>(0x3e369ec3u);
        m_Camera.m_Frame.m_Orient.e[2][2] = BitCast<float>(0x3caf8bdfu);
        m_Camera.m_Fov = 35.0f;
        m_Camera.m_NearPlane = 0.25f;
        m_Camera.m_FarPlane = 1000000.0f;
        return;
    }

    // RoomCameraInfo::operator= (06273370) inlined.
    size_t index = 0;
    for (index = 0; index < m_Cameras.size(); ++index)
    {
        RoomCameraInfo const* const candidate = m_Cameras[index];
        if (CallDacomStricmp(m_CameraName, candidate->m_Name) == 0)
        {
            m_Camera = *candidate;
            return;
        }
    }
}

// Ordinal 3777 at .text:062a8920, ICF-folded with other empty void() members. Retail's unload
// does nothing: it neither clears m_Loaded nor frees the room contents, so a later load() does
// not re-read the INI. The contents are freed only by destroy(), which ~RoomData runs when
// BaseData tears its Rooms list down. Callers: freelancer.exe FUN_00439b50 (per room on leaving
// a base) and Server.dll's BaseDB leave-base walk.
void RoomData::Unload()
{
}

// ---------------------------------------------------------------------------
// Extended RoomData methods
// ---------------------------------------------------------------------------

// 06277c10. The previous strings are not freed. read_Room_block passes the base id first and
// the room id second.
void RoomData::Init(unsigned newBaseID, unsigned newRoomID,
                    char const* newNickname, char const* newFile)
{
    m_BaseID = newBaseID;
    m_RoomID = newRoomID;
    MallocStrcpy(&m_Nickname, newNickname);
    MallocStrcpy(&m_File, newFile);
    m_Loaded = false;
}

// 06274540. Resets every field except +0x08 and frees NOTHING: the strings are dropped and the
// record vectors emptied with their records still allocated -- destroy() is the freeing path.
void RoomData::Clear()
{
    m_BaseID = 0;
    m_RoomID = 0;
    m_Nickname = nullptr;
    m_File = nullptr;
    int slot = 0;
    for (slot = 0; slot < 0x20; ++slot)
    {
        m_Animations[slot] = nullptr;
        m_AnimationLoop[slot] = false;
    }
    m_AnimationCount = 0;
    m_GoodscartScript = nullptr;
    m_GoodscartPriorityID = 0;
    m_CutoffShadowZFlag = false;
    m_CutoffShadowZ = 0.0f;
    m_ExtraShadowHeightOffset = 0.0f;
    m_Music.Clear();
    m_MusicLoop = true;
    m_Ambient.Clear();
    m_AmbientColor.x = 1.0f;
    m_AmbientColor.y = 1.0f;
    m_AmbientColor.z = 1.0f;
    m_ShadowLightPosition.x = 0.0f;
    m_ShadowLightPosition.y = 0.0f;
    m_ShadowLightPosition.z = 0.0f;
    m_ShadowLightDirection.x = 0.0f;
    m_ShadowLightDirection.y = 1.0f;
    m_ShadowLightDirection.z = 0.0f;
    m_ShadowLightColor.x = 0.0f;
    m_ShadowLightColor.y = 0.0f;
    m_ShadowLightColor.z = 0.0f;
    m_GlareLightPosition.x = 0.0f;
    m_GlareLightPosition.y = 0.0f;
    m_GlareLightPosition.z = 0.0f;
    m_GlareLightDirection.x = 0.0f;
    m_GlareLightDirection.y = 1.0f;
    m_GlareLightDirection.z = 0.0f;
    m_AmbientLoop = true;
    m_ShadowLight = false;
    m_ShadowLightWorldSpaceDir = true;
    m_GlareLight = false;
    m_GlareLightWorldSpaceDir = true;
    m_GlareLightColor.x = 0.0f;
    m_GlareLightColor.y = 0.0f;
    m_GlareLightColor.z = 0.0f;
    m_CameraName = nullptr;
    m_Camera.m_Name = nullptr;
    ResetRoomCamera(m_Camera);
    // The records are kept (leaked unless destroy() purged them first).
    m_Cameras.clear();
    m_Lights.clear();
    m_Props.clear();
    m_Setpoints.clear();
    m_CharacterPlacements.clear();
    m_ShipPlacements.clear();
    m_Hotspots.clear();
    m_FlashLightSets.clear();
    m_AmbientScripts.clear();
}

// 062748d0
void RoomData::Destroy()
{
    MallocStrfree(&m_Nickname);
    MallocStrfree(&m_File);
    int slot = 0;
    for (slot = 0; slot < m_AnimationCount; ++slot)
        MallocStrfree(&m_Animations[slot]);
    MallocStrfree(&m_GoodscartScript);
    m_Music.Clear();
    m_Ambient.Clear();
    MallocStrfree(&m_CameraName);
    m_Camera.Destroy();
    PurgeRoomRecords(m_Cameras);
    PurgeRoomRecords(m_Lights);
    PurgeRoomRecords(m_Props);
    PurgeRoomRecords(m_Setpoints);
    PurgeRoomRecords(m_CharacterPlacements);
    PurgeRoomRecords(m_ShipPlacements);
    PurgeRoomRecords(m_Hotspots);
    PurgeRoomRecords(m_FlashLightSets);
    PurgeRoomRecords(m_AmbientScripts);
    Clear();
}

void RoomData::Warn(INIReader* reader, bool error)
{
    // 06277090: the diagnostic was compiled out; only get_file_name is called.
    (void)error;
    reader->GetFileName();
}

// 06277c70
void RoomData::Fixup(long instance)
{
    SetupCamera();
    CHardpointSummary hpSum;
    if (instance != -1)
        hpSum.AnalyzeInstance(instance);
    FixupFlashLightList(instance, &hpSum);
    hpSum.Destroy();
}

// 06277d20
void RoomData::Unfixup()
{
    UnsetupCamera();
    UnfixupFlashLightList();
}

// 06277000. No null test.
void RoomData::FixupFlashLightList(long instance, CHardpointSummary const* hpSum)
{
    size_t setIndex = 0;
    for (setIndex = 0; setIndex < m_FlashLightSets.size(); ++setIndex)
        m_FlashLightSets[setIndex]->Fixup(instance, hpSum, this);
}

// 06277050. No null test.
void RoomData::UnfixupFlashLightList()
{
    size_t setIndex = 0;
    for (setIndex = 0; setIndex < m_FlashLightSets.size(); ++setIndex)
        m_FlashLightSets[setIndex]->Unfixup();
}

// 06277960. Re-opens the room ini; the index counts only [CharacterPlacement] blocks.
void RoomData::EnumerateCharacterPlacementINI(
    void(__cdecl* callback)(int, INIReader*, void*), void* context) const
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, m_File, DALib::g_Data);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return;

    int blockIndex = 0;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("CharacterPlacement"))
        {
            callback(blockIndex, &reader, context);
            ++blockIndex;
        }
    }
    reader.Close();
}

RoomCameraInfo const* RoomData::GetCameraInfo() const
{
    return &m_Camera;
}

// 06275490 -- [Room] / [Room_Info]. An unknown key calls get_file_name and drops the result.
void RoomData::ReadRoomInfoBlock(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("set_script"))
        {
            // Nothing is kept of the path.
            ReadSetScript(reader->GetValueString());
        }
        else if (reader->IsValue("mesh"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: mesh is obsolete in %s, use the setscript to specify the "
                  "room mesh\n",
                  g_RoomDataSource, 0x3d7, reader->GetFileName());
        }
        else if (reader->IsValue("animation"))
        {
            // No bound check: a 33rd name runs into the loop-flag array, as in retail.
            MallocStrcpy(&m_Animations[m_AnimationCount], reader->GetValueString());
            m_AnimationLoop[m_AnimationCount] = true;
            ++m_AnimationCount;
        }
        else if (reader->IsValue("animation_oneshot"))
        {
            MallocStrcpy(&m_Animations[m_AnimationCount], reader->GetValueString());
            m_AnimationLoop[m_AnimationCount] = false;
            ++m_AnimationCount;
        }
        else if (reader->IsValue("background_script"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: background_script is obsolete in %s, use scene\n",
                  g_RoomDataSource, 0x3f5, reader->GetFileName());
        }
        else if (reader->IsValue("background_script_oneshot"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: background_script_oneshot is obsolete in %s, use scene\n",
                  g_RoomDataSource, 0x3f9, reader->GetFileName());
        }
        else if (reader->IsValue("mission_vendor_type"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: mission_vendor_type is obsolete in %s\n",
                  g_RoomDataSource, 0x3fd, reader->GetFileName());
        }
        else if (reader->IsValue("goodscart_script"))
        {
            MallocStrcpy(&m_GoodscartScript, reader->GetValueString());
            m_GoodscartPriorityID = 0;
            if (!reader->IsValueEmpty(1))
            {
                char const* const priorityName = reader->GetValueString(1);
                RtcSlider::ValidateSetting(priorityName, reader->GetFileName());
                m_GoodscartPriorityID = CreateID(priorityName);
            }
        }
        else if (reader->IsValue("goodscart_script_fighter"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: goodscart_script_fighter is obsolete in %s, use "
                  "goodscart_script\n",
                  g_RoomDataSource, 0x410, reader->GetFileName());
        }
        else if (reader->IsValue("goodscart_script_elite"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: goodscart_script_elite is obsolete in %s, use "
                  "goodscart_script\n",
                  g_RoomDataSource, 0x414, reader->GetFileName());
        }
        else if (reader->IsValue("goodscart_script_freighter"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: goodscart_script_freighter is obsolete in %s, use "
                  "goodscart_script\n",
                  g_RoomDataSource, 0x418, reader->GetFileName());
        }
        else if (reader->IsValue("cutoff_shadow_z"))
        {
            m_CutoffShadowZFlag = true;
            m_CutoffShadowZ = reader->GetValueFloat(0);
        }
        else if (reader->IsValue("extra_shadow_height_offset"))
        {
            m_ExtraShadowHeightOffset = reader->GetValueFloat(0);
        }
        else if (reader->IsValue("news_material"))
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: news_material is obsolete in %s\n",
                  g_RoomDataSource, 0x427, reader->GetFileName());
        }
        else if (reader->IsValue("is_outside"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: is_outside is obsolete in %s\n",
                  g_RoomDataSource, 0x42b, reader->GetFileName());
        }
        else if (reader->IsValue("scene"))
        {
            ReadAmbientScript(reader);
        }
        else
        {
            reader->GetFileName();
        }
    }
}

// 062752b0 -- one "scene = [all,] ambient|traffic|once, script.thn [, priority]" line.
void RoomData::ReadAmbientScript(INIReader* reader)
{
    // Unbounded strcpy: a value over 0x100 bytes overruns the next slot, as in retail.
    char values[4][0x100];
    int valueCount = 0;
    while (valueCount < 4 && !reader->IsValueEmpty(valueCount))
    {
        strcpy(values[valueCount], reader->GetValueString(valueCount));
        ++valueCount;
    }

    int first = 0;
    if (valueCount >= 1 && CallDacomStricmp(values[0], "all") == 0)
        first = 1;
    valueCount -= first;
    if (valueCount != 2 && valueCount != 3)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Invalid scene = specification in [Room] block in file %s\n"
              "Expecting: scene = ambient|traffic|once, script.thn, [priority]\n",
              g_RoomDataSource, 0x38a, reader->GetFileName());
        return;
    }

    char const* const typeName = values[first];
    char const* const scriptPath = values[first + 1];
    char const* priorityName = nullptr;
    if (valueCount == 3)
        priorityName = values[first + 2];

    int type = 0;
    if (CallDacomStricmp(typeName, "ambient") == 0)
    {
        type = AMBIENT_SCRIPT_AMBIENT;
    }
    else if (CallDacomStricmp(typeName, "traffic") == 0)
    {
        type = AMBIENT_SCRIPT_TRAFFIC;
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: traffic ambient is obsolete in room .ini %s\n",
              g_RoomDataSource, 0x3a3, reader->GetFileName());
    }
    else if (CallDacomStricmp(typeName, "once") == 0)
    {
        type = AMBIENT_SCRIPT_ONCE;
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Invalid scene = specification in [Room] block in file %s\n"
              "Expecting: scene = ambient|traffic|once, script.thn\n",
              g_RoomDataSource, 0x3ad, reader->GetFileName());
        return;
    }

    unsigned priority = 0;
    if (priorityName != nullptr)
    {
        RtcSlider::ValidateSetting(priorityName, reader->GetFileName());
        priority = CreateID(priorityName);
    }

    AmbientScriptInfo* const script = AppendRoomRecord(m_AmbientScripts);
    script->m_Type = type;
    MallocStrcpy(&script->m_Path, scriptPath);
    script->m_Priority = priority;
}

// 06275aa0 -- [Camera]. The name goes into +0x1c4 without freeing the previous one.
void RoomData::ReadCameraBlock(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
            MallocStrcpy(&m_CameraName, reader->GetValueString());
        else if (reader->IsValue("index"))
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: index is obsolete in %s, use a camera name\n",
                  g_RoomDataSource, 0x4d7, reader->GetFileName());
        else if (reader->IsValue("near_plane"))
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: near_plane is obsolete in %s, use a camera name\n",
                  g_RoomDataSource, 0x4db, reader->GetFileName());
        else if (reader->IsValue("far_plane"))
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: far_plane is obsolete in %s, use a camera name\n",
                  g_RoomDataSource, 0x4df, reader->GetFileName());
        else
            reader->GetFileName();
    }
}

// 06275860 -- [Sound] / [Room_Sound]: "music" / "ambient" = id [, oneshot].
void RoomData::ReadSoundBlock(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("music"))
        {
            m_Music.m_ID = CreateID(reader->GetValueString(0));
            m_MusicLoop = true;
            if (!reader->IsValueEmpty(1) &&
                CallDacomStricmp(reader->GetValueString(1), "oneshot") == 0)
                m_MusicLoop = false;
        }
        else if (reader->IsValue("ambient"))
        {
            m_Ambient.m_ID = CreateID(reader->GetValueString(0));
            m_AmbientLoop = true;
            if (!reader->IsValueEmpty(1) &&
                CallDacomStricmp(reader->GetValueString(1), "oneshot") == 0)
                m_AmbientLoop = false;
        }
        else
        {
            reader->GetFileName();
        }
    }
}

void RoomData::ReadCharacterPlacementBlock(INIReader* reader)
{
    // 06276540. The block does not create a placement (read_set_script makes them from the
    // setpoints); it only gives an existing one its start script.
    char* name = nullptr;
    char* startScript = nullptr;
    while (reader->ReadValue())
    {
        // A repeated key overwrites the local without freeing it (retail).
        if (reader->IsValue("name"))
            MallocStrcpy(&name, reader->GetValueString());
        else if (reader->IsValue("start_script"))
            MallocStrcpy(&startScript, reader->GetValueString());
        else if (reader->IsValue("zoom_in"))
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: zoom_in in file %s is obsolete\n",
                  g_RoomDataSource, 0x635, reader->GetFileName());
        else if (reader->IsValue("zoom_out"))
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: zoom_out in file %s is obsolete\n",
                  g_RoomDataSource, 0x639, reader->GetFileName());
        else
            reader->GetFileName(); // called, result unused
    }

    // Reported, not a stop -- the lookup below still runs with the null name.
    if (name == nullptr)
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: [CharacterPlacement] in file %s did not supply name\n",
              g_RoomDataSource, 0x647, reader->GetFileName());

    // The last match wins.
    CharPlaceInfo* found = nullptr;
    size_t index = 0;
    for (index = 0; index < m_CharacterPlacements.size(); ++index)
    {
        if (CallDacomStricmp(name, m_CharacterPlacements[index]->m_Name) == 0)
            found = m_CharacterPlacements[index];
    }

    // +0x40; the previous start script is not freed.
    if (found != nullptr)
        MallocStrcpy(const_cast<char**>(&found->m_StartScript), startScript);
    else
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: [CharacterPlacement] in file %s refers to setpoint %s which does "
              "not exist\n",
              g_RoomDataSource, 0x656, reader->GetFileName(), name);

    MallocStrfree(&name);
    MallocStrfree(&startScript);
}

// 06276730. The placement is appended first (FUN_06279120), so even an empty block adds one.
// "name" names a room setpoint (find_setpoint inlined, last match wins): its name fills an
// unset +0x00 and its frame +0x04.
void RoomData::ReadPlayerShipPlacementBlock(INIReader* reader)
{
    ShipPlaceInfo* const place = AppendRoomRecord(m_ShipPlacements);
    place->m_IsPlayerShip = true;
    place->m_IsForSale = false;

    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
        {
            char const* const fileName = reader->GetFileName();
            char const* const setpointName = reader->GetValueString();
            SetpointInfo const* const setpoint = FindSetpoint(setpointName, fileName);
            if (setpoint != nullptr)
            {
                if (place->m_Nickname == nullptr)
                    MallocStrcpy(const_cast<char**>(&place->m_Nickname), setpoint->m_Name);
                place->m_Frame = setpoint->m_Frame;
            }
        }
        else if (reader->IsValue("landing_script"))
        {
            MallocStrcpy(const_cast<char**>(&place->m_LandingScript), reader->GetValueString());
        }
        else if (reader->IsValue("launching_script"))
        {
            MallocStrcpy(const_cast<char**>(&place->m_LaunchingScript),
                          reader->GetValueString());
        }
        else
        {
            reader->GetFileName();
        }
    }
}

// 062768b0 (also inlined in read_from_ini). As the player placement with only the "name" key.
void RoomData::ReadForSaleShipPlacementBlock(INIReader* reader)
{
    ShipPlaceInfo* const place = AppendRoomRecord(m_ShipPlacements);
    place->m_IsPlayerShip = false;
    place->m_IsForSale = true;

    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
        {
            char const* const fileName = reader->GetFileName();
            char const* const setpointName = reader->GetValueString();
            SetpointInfo const* const setpoint = FindSetpoint(setpointName, fileName);
            if (setpoint != nullptr)
            {
                if (place->m_Nickname == nullptr)
                    MallocStrcpy(const_cast<char**>(&place->m_Nickname), setpoint->m_Name);
                place->m_Frame = setpoint->m_Frame;
            }
        }
        else
        {
            reader->GetFileName();
        }
    }
}

void RoomData::ReadHotspotBlock(INIReader* reader)
{
    // RVA 0x169d0. The "behavior=" option table, .data:063eabc8 in table order; no match gives
    // -1.
    static const OptionSpec EXIT_DOOR_BEHAVIORS[] = {
        {"ExitDoor", HOTSPOT_EXIT_DOOR},                 {"NewsVendor", HOTSPOT_NEWS_VENDOR},
        {"MissionVendor", HOTSPOT_MISSION_VENDOR},       {"Launch", HOTSPOT_LAUNCH},
        {"StartDealer", HOTSPOT_START_DEALER},           {"StartShipDealer", HOTSPOT_START_SHIP_DEALER},
        {"FrontDesk", HOTSPOT_FRONT_DESK},               {"StartEquipDealer", HOTSPOT_START_EQUIP_DEALER},
        {"MoveRight", HOTSPOT_MOVE_RIGHT},               {"MoveLeft", HOTSPOT_MOVE_LEFT},
        {"VirtualRoom", HOTSPOT_VIRTUAL_ROOM},           {"Repair", HOTSPOT_REPAIR},
    };

    // Appended before the keys are read (FUN_06279400), so every [Hotspot] block adds an entry,
    // even an empty one.
    RoomButtonInfo& button = *AppendRoomRecord(m_Hotspots);

    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
            button.m_Name = MallocCopy(reader->GetValueString());
        else if (reader->IsValue("behavior"))
        {
            char const* text = MallocCopy(reader->GetValueString());
            button.m_Behavior = (int)SelectOptionFromString(
                const_cast<char*>(text), EXIT_DOOR_BEHAVIORS,
                (int)(sizeof(EXIT_DOOR_BEHAVIORS) / sizeof(EXIT_DOOR_BEHAVIORS[0])),
                reader->GetFileName());
            MallocStrfree(const_cast<char**>(&text));
        }
        // %s is the ADDRESS of INI_Reader::get_name (see INIReaderGetNameCode), as in retail.
        else if (reader->IsValue("zoom_in"))
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: zoom_in is obsolete in ini file %s\n",
                  g_RoomDataSource, 0x6e7, INIReaderGetNameCode());
        else if (reader->IsValue("zoom_out"))
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: zoom_out is obsolete in ini file %s\n",
                  g_RoomDataSource, 0x6eb, INIReaderGetNameCode());
        else if (reader->IsValue("room_switch"))
            button.m_RoomSwitch = MallocCopy(reader->GetValueString());
        else if (reader->IsValue("virtual_room"))
            button.m_VirtualRoom = MallocCopy(reader->GetValueString());
        else if (reader->IsValue("set_virtual_room"))
            button.m_SetVirtualRoom = MallocCopy(reader->GetValueString());
        // _ftol (64-bit truncation, low dword kept) on the unrounded x87 value, OR'ed in.
        else if (reader->IsValue("state_send"))
            button.m_StateSend |= (unsigned int)(__int64)reader->ValueNum(0);
        else if (reader->IsValue("state_read"))
            button.m_StateRead |= (unsigned int)(__int64)reader->ValueNum(0);
        else if (reader->IsValue("state_transition"))
        {
            // All four slots in use -> the value is dropped.
            int slot = 0;
            for (slot = 0; slot < 4; ++slot)
            {
                if (button.m_StateTransition[slot] == nullptr)
                {
                    button.m_StateTransition[slot] = MallocCopy(reader->GetValueString());
                    break;
                }
            }
        }
        else
            reader->GetFileName(); // called, result unused
    }
}

void RoomData::ReadFlashLightSetBlock(INIReader* reader)
{
    // 0x06276c00 (append FUN_06279670, Mode at +0x1c).
    FlashLightSetInfo* const set = AppendRoomRecord(m_FlashLightSets);
    set->m_Mode = FLASH_LIGHT_MODE_SET;
    ReadFlashLightKeys(*reader, *set, false);
}

void RoomData::ReadFlashLightLineBlock(INIReader* reader)
{
    // 0x06276df0
    FlashLightSetInfo* const set = AppendRoomRecord(m_FlashLightSets);
    set->m_Mode = FLASH_LIGHT_MODE_LINE;
    ReadFlashLightKeys(*reader, *set, true);
}

// 06275960. Direction into +0x30, the D3DLIGHT8 into +0x3c, Type into +0xa4. Id is never read.
void RoomData::AddSetScriptLight(unsigned long id, Csys const& frame,
                                    ThornLightProperties const* props, unsigned char type)
{
    (void)id;
    RoomLightInfo* const light = AppendRoomRecord(m_Lights);
    light->m_Frame = frame;
    light->m_Direction = props->direction;
    // The blob from its +0x28 (Type) to its end: the 0x1a dwords of the D3DLIGHT8.
    static_assert(sizeof(ThornLightProps) - offsetof(ThornLightProps, type) == 0x1a * sizeof(unsigned),
                  "the light blob's D3DLIGHT8 tail is 0x1a dwords");
    memcpy(&light->m_Mode, &props->type, 0x1a * sizeof(unsigned));
    light->m_Type = type;
}

// 062759b0
void RoomData::AddSetScriptProp(char const* templateObject, char const* name, int category,
                                   Csys const& frame, bool visible, bool lit, bool fog,
                                   bool roomMain, unsigned char lightGroup, signed char layer,
                                   unsigned long renderType, char const* loadout,
                                   unsigned long priorityID, bool runningLights)
{
    RoomPropInfo* const prop = AppendRoomRecord(m_Props);
    MallocStrcpy(const_cast<char**>(&prop->m_Template), templateObject);
    MallocStrcpy(const_cast<char**>(&prop->m_Name), name);
    prop->m_Category = category;
    prop->m_Frame = frame;
    prop->m_Visible = visible;
    prop->m_Lit = lit;
    prop->m_Fog = fog;
    prop->m_RoomMain = roomMain;
    prop->m_LightGroup = lightGroup;
    prop->m_Layer = (unsigned char)layer;
    prop->m_RenderType = renderType;
    MallocStrcpy(const_cast<char**>(&prop->m_Loadout), loadout);
    prop->m_PriorityID = priorityID;
    prop->m_RunningLights = runningLights;
}

// 06275a50. No null test on the properties.
void RoomData::AddSetScriptCamera(unsigned long id, Csys const& frame, char const* name,
                                     ThornCameraProperties const* camProps)
{
    (void)id;
    RoomCameraInfo* const info = AppendRoomRecord(m_Cameras);
    MallocStrcpy(const_cast<char**>(&info->m_Name), name);
    info->m_Frame = frame;
    info->m_Fov = camProps->fovh;
    info->m_NearPlane = camProps->nearPlane;
    info->m_FarPlane = camProps->farPlane;
}

// 06276180. The id and the entity are not read.
void RoomData::AddSetScriptSetpoint(unsigned long id, Csys const& frame, char const* name,
                                       ThornEntity const* entity)
{
    (void)id;
    (void)entity;
    SetpointInfo* const setpoint = AppendRoomRecord(m_Setpoints);
    MallocStrcpy(const_cast<char**>(&setpoint->m_Name), name);
    setpoint->m_Frame = frame;
    setpoint->m_Props.ExtractFromName(name);
}

// 06275f30
void RoomData::UnsetupCamera()
{
    m_Camera.Destroy();
}

// 06275fa0. The LAST match wins.
RoomCameraInfo const* RoomData::FindCamera(char const* name, char const* scriptName) const
{
    RoomCameraInfo const* found = nullptr;
    size_t index = 0;
    for (index = 0; index < m_Cameras.size(); ++index)
    {
        if (CallDacomStricmp(name, m_Cameras[index]->m_Name) == 0)
            found = m_Cameras[index];
    }
    if (found == nullptr)
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: script %s calls for camera %s which does not exist in room "
              ".ini = %s\n",
              g_RoomDataSource, 0x557, scriptName, name, m_File);
    return found;
}

// 06276030 (make_setpoint_name_generic inlined). The LAST match wins; the miss error names the
// reduced pattern.
RoomCameraInfo const* RoomData::FindCameraGeneric(char const* pattern, char const* scriptName) const
{
    char generic[0x400];
    MakeSetpointNameGeneric(pattern, generic);

    RoomCameraInfo const* found = nullptr;
    size_t index = 0;
    for (index = 0; index < m_Cameras.size(); ++index)
    {
        char candidate[0x400];
        MakeSetpointNameGeneric(m_Cameras[index]->m_Name, candidate);
        if (CallDacomStricmp(generic, candidate) == 0)
            found = m_Cameras[index];
    }
    if (found == nullptr)
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: script %s calls for a camera name matching */%s/*, but none "
              "exist in room .ini = %s\n",
              g_RoomDataSource, 0x578, scriptName, generic, m_File);
    return found;
}

// 062761c0. The LAST match wins.
SetpointInfo const* RoomData::FindSetpoint(char const* name, char const* scriptName) const
{
    SetpointInfo const* found = nullptr;
    size_t index = 0;
    for (index = 0; index < m_Setpoints.size(); ++index)
    {
        if (CallDacomStricmp(name, m_Setpoints[index]->m_Name) == 0)
            found = m_Setpoints[index];
    }
    if (found == nullptr)
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: script %s calls for setpoint %s which does not exist in room "
              ".ini = %s\n",
              g_RoomDataSource, 0x5a8, scriptName, name, m_File);
    return found;
}

// 06276250. As find_camera_generic, but the miss error names the pattern as given, not its
// reduction.
SetpointInfo const* RoomData::FindSetpointGeneric(char const* pattern, char const* scriptName) const
{
    char generic[0x400];
    MakeSetpointNameGeneric(pattern, generic);

    SetpointInfo const* found = nullptr;
    size_t index = 0;
    for (index = 0; index < m_Setpoints.size(); ++index)
    {
        char candidate[0x400];
        MakeSetpointNameGeneric(m_Setpoints[index]->m_Name, candidate);
        if (CallDacomStricmp(generic, candidate) == 0)
            found = m_Setpoints[index];
    }
    if (found == nullptr)
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: script %s calls for setpoint %s which does not exist in room "
              ".ini = %s\n",
              g_RoomDataSource, 0x5c8, scriptName, pattern, m_File);
    return found;
}

// 062763b0. The LAST match wins, no message.
CharPlaceInfo* RoomData::FindCharacterPlacement(char const* name)
{
    CharPlaceInfo* found = nullptr;
    size_t index = 0;
    for (index = 0; index < m_CharacterPlacements.size(); ++index)
    {
        if (CallDacomStricmp(name, m_CharacterPlacements[index]->m_Name) == 0)
            found = m_CharacterPlacements[index];
    }
    return found;
}

// 06276420 (find_setpoint inlined). No null test on OutFrame.
SetpointInfo const* RoomData::ApplySetpoint(char const* name, char** outName,
                                             Csys* outFrame, char const* scriptName)
{
    SetpointInfo const* const setpoint = FindSetpoint(name, scriptName);
    if (setpoint == nullptr)
        return nullptr;
    if (outName != nullptr && *outName == nullptr)
        MallocStrcpy(outName, setpoint->m_Name);
    *outFrame = setpoint->m_Frame;
    return setpoint;
}

// 062764e0. The part between the first and the last '/' (unbounded strcpy); fewer than two
// slashes yield "".
void __cdecl RoomData::MakeSetpointNameGeneric(char const* name, char* outGeneric)
{
    char const* const firstSlash = strchr(name, '/');
    if (firstSlash != nullptr)
    {
        strcpy(outGeneric, firstSlash + 1);
        char* const lastSlash = strrchr(outGeneric, '/');
        if (lastSlash != nullptr)
        {
            *lastSlash = '\0';
            return;
        }
    }
    strcpy(outGeneric, "");
}
