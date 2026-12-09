// RoomData, the scene description of one room of a base.
//
// Reads a room's INI (cameras, setpoints, characters, ships, props, lights, hotspots) and its
// Thorn script. Also the room record templates and the FlashLightSet / FlashLightLine key reader.
// The Thorn script glue it reads rooms through is in ThornScript.cpp.
//
// Retail: Common.dll, Common\RoomData.cpp.

#include "Common/RoomData.h"
#include "Archetypes/GoodsInternal.h"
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
} // namespace

// Shared body of RoomData::read_FlashLightSet_block (0x06276c00) and
// read_FlashLightLine_block (0x06276df0), which differ only in the Mode they stamp and in
// whether they accept the "numlights" key.
void FlashLightSetInfo::ReadFlashLightKeys(INIReader& reader, bool acceptNumLights)
{
    // 1.0f/255.0f, the .rdata float at 0639ac78.
    const float BYTE_TO_UNIT = 0.003921568859368563f;

    if (!reader.ReadValue())
        return;

    do
    {
        if (reader.IsValue("color"))
        {
            m_ColorR = reader.GetValueFloat(0);
            m_ColorG = reader.GetValueFloat(1);
            m_ColorB = reader.GetValueFloat(2);
        }
        else if (reader.IsValue("icolor"))
        {
            // Values 0 and 1 are rounded to float before the multiply; value 2 is still
            // the unrounded x87 result when its multiply runs (value_num).
            m_ColorR = reader.GetValueFloat(0) * BYTE_TO_UNIT;
            m_ColorG = reader.GetValueFloat(1) * BYTE_TO_UNIT;
            m_ColorB = (float)(reader.ValueNum(2) * (double)BYTE_TO_UNIT);
        }
        else if (reader.IsValue("scale"))
        {
            m_Scale = reader.GetValueFloat(0);   // +0x0c
        }
        else if (reader.IsValue("gap"))
        {
            m_Gap = reader.GetValueFloat(0);   // +0x10
        }
        else if (reader.IsValue("blink"))
        {
            m_Blink = reader.GetValueFloat(0);   // +0x14
        }
        else if (reader.IsValue("endpause"))
        {
            m_EndPause = reader.GetValueFloat(0);   // +0x18
        }
        else if (reader.IsValue("hardpoint"))
        {
            // Retail quirk: "hardpoint" and "setpoint" share ONE counter at +0xe20, so they
            // advance the same slot index. The 64-slot arrays are not bound-checked: a 65th
            // name runs on into the next bank, reproduced as is.
            MallocStrcpy(const_cast<char**>(&m_HardpointNames[m_NumLights]),
                          reader.GetValueString());
            m_NumLights += 1;
        }
        else if (reader.IsValue("setpoint"))
        {
            // m_SetpointNames at +0x120.
            MallocStrcpy(const_cast<char**>(&m_SetpointNames[m_NumLights]),
                          reader.GetValueString());
            m_NumLights += 1;
        }
        else if (acceptNumLights && reader.IsValue("numlights"))
        {
            // Line blocks only. +0xe24, truncated from the unrounded x87 value.
            m_NumLineLights = (long)reader.ValueNum(0);
        }
        // Retail's final else calls get_file_name and discards the result (a gutted
        // diagnostic).
    } while (reader.ReadValue());
}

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
        camera.Frame.Pos.x = 0.0f;
        camera.Frame.Pos.y = 0.0f;
        camera.Frame.Pos.z = 0.0f;
        MatrixSetIdentity(camera.Frame.Orient);
        camera.Fov = 35.0f;
        camera.NearPlane = 0.25f;
        camera.FarPlane = 1000000.0f;
    }
} // namespace

// +0x08 is not written (see the header).
// Retail: 0x06274150
RoomData::RoomData()
{
    Music.Clear();
    Ambient.Clear();
    Clear();
}

// The vectors are already empty after destroy(), so the purges find nothing, as in
// retail. Retail destroys the camera (+0x1c8) before the purges; the port leaves it to its
// member dtor (disjoint members).
// Retail: 0x06274300
RoomData::~RoomData()
{
    Destroy();
    PurgeRoomRecords(AmbientScripts);
    PurgeRoomRecords(FlashLightSets);
    PurgeRoomRecords(Hotspots);
    PurgeRoomRecords(ShipPlacements);
    PurgeRoomRecords(CharacterPlacements);
    PurgeRoomRecords(Setpoints);
    PurgeRoomRecords(Props);
    PurgeRoomRecords(Lights);
    PurgeRoomRecords(Cameras);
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
        math->TransformMatrix(turned, frame.Orient, blobDirection);
        double const lengthSq = (double)turned.x * turned.x +
                                (double)turned.y * turned.y +
                                (double)turned.z * turned.z;
        double const invLength = 1.0 / sqrt(lengthSq);
        out.x = (float)(turned.x * invLength);
        out.y = (float)(turned.y * invLength);
        out.z = (float)(turned.z * invLength);
    }
} // namespace

// Files every entity of the set script by type; add_set_script_Prop / _Camera /
// _Setpoint / _light are inlined in retail. Then one CharPlaceInfo per setpoint whose name
// follows the zs/zg convention.
// Retail: 0x06274b40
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
        CsysFromPosOrient(frame, entity->Pos, entity->Orient);
        char const* const templateObject = entity->TemplateName;
        char const* const name = entity->Name;
        unsigned char const lightGroup = entity->LtGrp;
        signed char const layer = (signed char)entity->SrtGrp;
        int const type = entity->Type;
        unsigned const flags = (unsigned)entity->Flags;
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
                                  static_cast<ThornCameraProperties const*>(&entity->Camera));
            AddSetScriptSetpoint(0, frame, name, entity);
        }
        else if (type == THORN_ENTITY_LIGHT)
        {
            // The 0x90-byte light blob at +0x44. +0x0c direction, +0x20 the light's on flag,
            // +0x28 a D3DLIGHT8 (its type at +0x28, the diffuse colour at +0x2c).
            ThornLightProps const& blob = entity->Light;
            Vector blobDirection;
            blobDirection.x = blob.Direction.x;
            blobDirection.y = blob.Direction.y;
            blobDirection.z = blob.Direction.z;
            int const lightType = blob.D3d.Type;
            Vector blobColor;
            blobColor.x = blob.D3d.Diffuse[0];
            blobColor.y = blob.D3d.Diffuse[1];
            blobColor.z = blob.D3d.Diffuse[2];
            if (CallDacomStricmp(name, "LtShadowSource") == 0)
            {
                ShadowLight = true;
                if (lightType == D3DLIGHT_DIRECTIONAL)
                {
                    TurnLightDirection(frame, blobDirection, ShadowLightDirection);
                    ShadowLightWorldSpaceDir = true;
                }
                else
                {
                    ShadowLightPosition = frame.Pos;
                    ShadowLightWorldSpaceDir = false;
                }
                ShadowLightColor = blobColor;
            }
            else if (CallDacomStricmp(name, "LtGlareSource") == 0)
            {
                GlareLight = true;
                if (lightType == D3DLIGHT_DIRECTIONAL)
                {
                    TurnLightDirection(frame, blobDirection, GlareLightDirection);
                    GlareLightWorldSpaceDir = true;
                }
                else
                {
                    GlareLightPosition = frame.Pos;
                    GlareLightWorldSpaceDir = false;
                }
                GlareLightColor = blobColor;
            }
            else if (blob.On != 0)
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
            AmbientColor.x = AmbientChannel(entity->SceneBlob[0]);
            AmbientColor.y = AmbientChannel(entity->SceneBlob[1]);
            AmbientColor.z = AmbientChannel(entity->SceneBlob[2]);
        }
    }

    // Retail calls DAEngine_release_filesystem here, the same folded body.
    ThornScriptDestroy(&engine);

    // Every setpoint whose name follows the zs/zg convention gets a placement (FUN_06278e20).
    size_t setpointIndex = 0;
    for (setpointIndex = 0; setpointIndex < Setpoints.size(); ++setpointIndex)
    {
        SetpointInfo const* const setpoint = Setpoints[setpointIndex];
        if (!setpoint->Props.Valid)
            continue;
        CharPlaceInfo* const place = AppendRoomRecord(CharacterPlacements);
        MallocStrcpy(const_cast<char**>(&place->Name), setpoint->Name);
        place->Frame = setpoint->Frame;
        place->CharType = setpoint->Props.CharType;
        place->Posture = setpoint->Props.Posture;
        place->ZoneScript = setpoint->Props.ZoneScript;
    }
}

// An unopenable file is silently nothing; the headers are tested in retail order and
// an unknown header is passed over.
// Retail: 0x062770a0
void RoomData::ReadFromINI(char const* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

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

// Retail: 0x06277c50
void RoomData::Load()
{
    if (!Loaded)
        ReadFromINI(FilePath);
    Loaded = true;
}

// The camera's name pointer is zeroed WITHOUT a free (a name left by an earlier
// setup_Camera with no unsetup_Camera in between leaks, as in retail). The three debug names
// install a fixed pose (retail immediates); any other name takes the FIRST camera of +0x134
// with that name.
// Retail: 0x06275bb0
void RoomData::SetupCamera()
{
    Camera.Name = nullptr;
    ResetRoomCamera(Camera);

    if (CameraName == nullptr)
    {
        // The defaults are written once more.
        ResetRoomCamera(Camera);
        return;
    }

    if (CallDacomStricmp(CameraName, "debug_detailtest") == 0)
    {
        Camera.Frame.Pos.x = BitCast<float>(0xbf804189);
        Camera.Frame.Pos.y = BitCast<float>(0x3fb58106u);
        Camera.Frame.Pos.z = BitCast<float>(0x4033a5e3u);
        Camera.Frame.Orient.e[0][0] = BitCast<float>(0x3f7c28f6u);
        Camera.Frame.Orient.e[0][1] = BitCast<float>(0xbcfc5048);
        Camera.Frame.Orient.e[0][2] = BitCast<float>(0x3e2dab9fu);
        Camera.Frame.Orient.e[1][0] = BitCast<float>(0xbaaa64c3);
        Camera.Frame.Orient.e[1][1] = BitCast<float>(0x3f7b8bacu);
        Camera.Frame.Orient.e[1][2] = BitCast<float>(0x3e3dbf48u);
        Camera.Frame.Orient.e[2][0] = BitCast<float>(0xbe3089a0);
        Camera.Frame.Orient.e[2][1] = BitCast<float>(0xbe3b2fec);
        Camera.Frame.Orient.e[2][2] = BitCast<float>(0x3f77c84bu);
        Camera.Fov = 35.0f;
        Camera.NearPlane = 0.25f;
        Camera.FarPlane = 1000000.0f;
        return;
    }

    if (CallDacomStricmp(CameraName, "debug_straight_up") == 0)
    {
        Camera.Frame.Pos.x = 0.0f;
        Camera.Frame.Pos.y = 0.0f;
        Camera.Frame.Pos.z = 0.0f;
        Camera.Frame.Orient.e[0][0] = 1.0f;
        Camera.Frame.Orient.e[0][1] = 0.0f;
        Camera.Frame.Orient.e[0][2] = 0.0f;
        Camera.Frame.Orient.e[1][0] = 0.0f;
        Camera.Frame.Orient.e[1][1] = 0.0f;
        Camera.Frame.Orient.e[1][2] = -1.0f;
        Camera.Frame.Orient.e[2][0] = 0.0f;
        Camera.Frame.Orient.e[2][1] = 1.0f;
        Camera.Frame.Orient.e[2][2] = 0.0f;
        Camera.Fov = 35.0f;
        Camera.NearPlane = 0.25f;
        Camera.FarPlane = 1000000.0f;
        return;
    }

    if (CallDacomStricmp(CameraName, "debug_anim") == 0)
    {
        // FUN_06275ee0 builds the 3x3 from three COLUMN vectors.
        Camera.Frame.Pos.x = BitCast<float>(0xc0343958);
        Camera.Frame.Pos.y = BitCast<float>(0x3f9851ecu);
        Camera.Frame.Pos.z = BitCast<float>(0x409ff7cfu);
        Camera.Frame.Orient.e[0][0] = BitCast<float>(0x3d252157u);
        Camera.Frame.Orient.e[1][0] = BitCast<float>(0xbdd2dcb1);
        Camera.Frame.Orient.e[2][0] = BitCast<float>(0xbf7e6e44);
        Camera.Frame.Orient.e[0][1] = BitCast<float>(0xbe333db0);
        Camera.Frame.Orient.e[1][1] = BitCast<float>(0x3f7a8390u);
        Camera.Frame.Orient.e[2][1] = BitCast<float>(0xbdde2ac3);
        Camera.Frame.Orient.e[0][2] = BitCast<float>(0x3f7bd662u);
        Camera.Frame.Orient.e[1][2] = BitCast<float>(0x3e369ec3u);
        Camera.Frame.Orient.e[2][2] = BitCast<float>(0x3caf8bdfu);
        Camera.Fov = 35.0f;
        Camera.NearPlane = 0.25f;
        Camera.FarPlane = 1000000.0f;
        return;
    }

    // RoomCameraInfo::operator= (06273370) inlined.
    size_t index = 0;
    for (index = 0; index < Cameras.size(); ++index)
    {
        RoomCameraInfo const* const candidate = Cameras[index];
        if (CallDacomStricmp(CameraName, candidate->Name) == 0)
        {
            Camera = *candidate;
            return;
        }
    }
}

// Ordinal 3777 at .text:062a8920, ICF-folded with other empty void() members. Retail's unload
// does nothing: it neither clears Loaded nor frees the room contents, so a later load() does
// not re-read the INI. The contents are freed only by destroy(), which ~RoomData runs when
// BaseData tears its Rooms list down. Callers: freelancer.exe FUN_00439b50 (per room on leaving
// a base) and Server.dll's BaseDB leave-base walk.
void RoomData::Unload()
{
}

// ---------------------------------------------------------------------------
// Extended RoomData methods
// ---------------------------------------------------------------------------

// The previous strings are not freed. read_Room_block passes the base id first and
// the room id second.
// Retail: 0x06277c10
void RoomData::Init(unsigned newBaseID, unsigned newRoomID,
                    char const* newNickname, char const* newFile)
{
    BaseID = newBaseID;
    RoomID = newRoomID;
    MallocStrcpy(&Nickname, newNickname);
    MallocStrcpy(&FilePath, newFile);
    Loaded = false;
}

// Resets every field except +0x08 and frees NOTHING: the strings are dropped and the
// record vectors emptied with their records still allocated -- destroy() is the freeing path.
// Retail: 0x06274540
void RoomData::Clear()
{
    BaseID = 0;
    RoomID = 0;
    Nickname = nullptr;
    FilePath = nullptr;
    int slot = 0;
    for (slot = 0; slot < 0x20; ++slot)
    {
        Animations[slot] = nullptr;
        AnimationLoop[slot] = false;
    }
    AnimationCount = 0;
    GoodscartScript = nullptr;
    GoodscartPriorityID = 0;
    CutoffShadowZFlag = false;
    CutoffShadowZ = 0.0f;
    ExtraShadowHeightOffset = 0.0f;
    Music.Clear();
    MusicLoop = true;
    Ambient.Clear();
    AmbientColor.x = 1.0f;
    AmbientColor.y = 1.0f;
    AmbientColor.z = 1.0f;
    ShadowLightPosition.x = 0.0f;
    ShadowLightPosition.y = 0.0f;
    ShadowLightPosition.z = 0.0f;
    ShadowLightDirection.x = 0.0f;
    ShadowLightDirection.y = 1.0f;
    ShadowLightDirection.z = 0.0f;
    ShadowLightColor.x = 0.0f;
    ShadowLightColor.y = 0.0f;
    ShadowLightColor.z = 0.0f;
    GlareLightPosition.x = 0.0f;
    GlareLightPosition.y = 0.0f;
    GlareLightPosition.z = 0.0f;
    GlareLightDirection.x = 0.0f;
    GlareLightDirection.y = 1.0f;
    GlareLightDirection.z = 0.0f;
    AmbientLoop = true;
    ShadowLight = false;
    ShadowLightWorldSpaceDir = true;
    GlareLight = false;
    GlareLightWorldSpaceDir = true;
    GlareLightColor.x = 0.0f;
    GlareLightColor.y = 0.0f;
    GlareLightColor.z = 0.0f;
    CameraName = nullptr;
    Camera.Name = nullptr;
    ResetRoomCamera(Camera);
    // The records are kept (leaked unless destroy() purged them first).
    Cameras.clear();
    Lights.clear();
    Props.clear();
    Setpoints.clear();
    CharacterPlacements.clear();
    ShipPlacements.clear();
    Hotspots.clear();
    FlashLightSets.clear();
    AmbientScripts.clear();
}

// Retail: 0x062748d0
void RoomData::Destroy()
{
    MallocStrfree(&Nickname);
    MallocStrfree(&FilePath);
    int slot = 0;
    for (slot = 0; slot < AnimationCount; ++slot)
        MallocStrfree(&Animations[slot]);
    MallocStrfree(&GoodscartScript);
    Music.Clear();
    Ambient.Clear();
    MallocStrfree(&CameraName);
    Camera.Destroy();
    PurgeRoomRecords(Cameras);
    PurgeRoomRecords(Lights);
    PurgeRoomRecords(Props);
    PurgeRoomRecords(Setpoints);
    PurgeRoomRecords(CharacterPlacements);
    PurgeRoomRecords(ShipPlacements);
    PurgeRoomRecords(Hotspots);
    PurgeRoomRecords(FlashLightSets);
    PurgeRoomRecords(AmbientScripts);
    Clear();
}

void RoomData::Warn(INIReader* reader, bool error)
{
    // 06277090: the diagnostic was compiled out; only get_file_name is called.
    (void)error;
    reader->GetFileName();
}

// Retail: 0x06277c70
void RoomData::Fixup(long instance)
{
    SetupCamera();
    CHardpointSummary hpSum;
    if (instance != -1)
        hpSum.AnalyzeInstance(instance);
    FixupFlashLightList(instance, &hpSum);
    hpSum.Destroy();
}

// Retail: 0x06277d20
void RoomData::Unfixup()
{
    UnsetupCamera();
    UnfixupFlashLightList();
}

// No null test.
// Retail: 0x06277000
void RoomData::FixupFlashLightList(long instance, CHardpointSummary const* hpSum)
{
    size_t setIndex = 0;
    for (setIndex = 0; setIndex < FlashLightSets.size(); ++setIndex)
        FlashLightSets[setIndex]->Fixup(instance, hpSum, this);
}

// No null test.
// Retail: 0x06277050
void RoomData::UnfixupFlashLightList()
{
    size_t setIndex = 0;
    for (setIndex = 0; setIndex < FlashLightSets.size(); ++setIndex)
        FlashLightSets[setIndex]->Unfixup();
}

// Re-opens the room ini; the index counts only [CharacterPlacement] blocks.
// Retail: 0x06277960
void RoomData::EnumerateCharacterPlacementINI(
    void(__cdecl* callback)(int, INIReader*, void*), void* context) const
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, FilePath, DALib::g_DataFileSystem);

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
    return &Camera;
}

// [Room] / [Room_Info]. An unknown key calls get_file_name and drops the result.
// Retail: 0x06275490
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
            MallocStrcpy(&Animations[AnimationCount], reader->GetValueString());
            AnimationLoop[AnimationCount] = true;
            ++AnimationCount;
        }
        else if (reader->IsValue("animation_oneshot"))
        {
            MallocStrcpy(&Animations[AnimationCount], reader->GetValueString());
            AnimationLoop[AnimationCount] = false;
            ++AnimationCount;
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
            MallocStrcpy(&GoodscartScript, reader->GetValueString());
            GoodscartPriorityID = 0;
            if (!reader->IsValueEmpty(1))
            {
                char const* const priorityName = reader->GetValueString(1);
                RtcSlider::ValidateSetting(priorityName, reader->GetFileName());
                GoodscartPriorityID = CreateID(priorityName);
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
            CutoffShadowZFlag = true;
            CutoffShadowZ = reader->GetValueFloat(0);
        }
        else if (reader->IsValue("extra_shadow_height_offset"))
        {
            ExtraShadowHeightOffset = reader->GetValueFloat(0);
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

// One "scene = [all,] ambient|traffic|once, script.thn [, priority]" line.
// Retail: 0x062752b0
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

    AmbientScriptInfo* const script = AppendRoomRecord(AmbientScripts);
    script->Type = type;
    MallocStrcpy(&script->Path, scriptPath);
    script->Priority = priority;
}

// [Camera]. The name goes into +0x1c4 without freeing the previous one.
// Retail: 0x06275aa0
void RoomData::ReadCameraBlock(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
            MallocStrcpy(&CameraName, reader->GetValueString());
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

// [Sound] / [Room_Sound]: "music" / "ambient" = id [, oneshot].
// Retail: 0x06275860
void RoomData::ReadSoundBlock(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("music"))
        {
            Music.ID = CreateID(reader->GetValueString(0));
            MusicLoop = true;
            if (!reader->IsValueEmpty(1) &&
                CallDacomStricmp(reader->GetValueString(1), "oneshot") == 0)
                MusicLoop = false;
        }
        else if (reader->IsValue("ambient"))
        {
            Ambient.ID = CreateID(reader->GetValueString(0));
            AmbientLoop = true;
            if (!reader->IsValueEmpty(1) &&
                CallDacomStricmp(reader->GetValueString(1), "oneshot") == 0)
                AmbientLoop = false;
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
    for (index = 0; index < CharacterPlacements.size(); ++index)
    {
        if (CallDacomStricmp(name, CharacterPlacements[index]->Name) == 0)
            found = CharacterPlacements[index];
    }

    // +0x40; the previous start script is not freed.
    if (found != nullptr)
        MallocStrcpy(const_cast<char**>(&found->StartScript), startScript);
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
    ShipPlaceInfo* const place = AppendRoomRecord(ShipPlacements);
    place->IsPlayerShip = true;
    place->IsForSale = false;

    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
        {
            char const* const fileName = reader->GetFileName();
            char const* const setpointName = reader->GetValueString();
            SetpointInfo const* const setpoint = FindSetpoint(setpointName, fileName);
            if (setpoint != nullptr)
            {
                if (place->Nickname == nullptr)
                    MallocStrcpy(const_cast<char**>(&place->Nickname), setpoint->Name);
                place->Frame = setpoint->Frame;
            }
        }
        else if (reader->IsValue("landing_script"))
        {
            MallocStrcpy(const_cast<char**>(&place->LandingScript), reader->GetValueString());
        }
        else if (reader->IsValue("launching_script"))
        {
            MallocStrcpy(const_cast<char**>(&place->LaunchingScript),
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
    ShipPlaceInfo* const place = AppendRoomRecord(ShipPlacements);
    place->IsPlayerShip = false;
    place->IsForSale = true;

    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
        {
            char const* const fileName = reader->GetFileName();
            char const* const setpointName = reader->GetValueString();
            SetpointInfo const* const setpoint = FindSetpoint(setpointName, fileName);
            if (setpoint != nullptr)
            {
                if (place->Nickname == nullptr)
                    MallocStrcpy(const_cast<char**>(&place->Nickname), setpoint->Name);
                place->Frame = setpoint->Frame;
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
    RoomButtonInfo& button = *AppendRoomRecord(Hotspots);

    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
            button.Name = MallocCopy(reader->GetValueString());
        else if (reader->IsValue("behavior"))
        {
            char const* text = MallocCopy(reader->GetValueString());
            button.Behavior = (int)SelectOptionFromString(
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
            button.RoomSwitch = MallocCopy(reader->GetValueString());
        else if (reader->IsValue("virtual_room"))
            button.VirtualRoom = MallocCopy(reader->GetValueString());
        else if (reader->IsValue("set_virtual_room"))
            button.SetVirtualRoom = MallocCopy(reader->GetValueString());
        // _ftol (64-bit truncation, low dword kept) on the unrounded x87 value, OR'ed in.
        else if (reader->IsValue("state_send"))
            button.StateSend |= (unsigned int)(__int64)reader->ValueNum(0);
        else if (reader->IsValue("state_read"))
            button.StateRead |= (unsigned int)(__int64)reader->ValueNum(0);
        else if (reader->IsValue("state_transition"))
        {
            // All four slots in use -> the value is dropped.
            int slot = 0;
            for (slot = 0; slot < 4; ++slot)
            {
                if (button.StateTransition[slot] == nullptr)
                {
                    button.StateTransition[slot] = MallocCopy(reader->GetValueString());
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
    FlashLightSetInfo* const set = AppendRoomRecord(FlashLightSets);
    set->SetMode(FLASH_LIGHT_MODE_SET);
    set->ReadFlashLightKeys(*reader, false);
}

// Retail: 0x06276df0
void RoomData::ReadFlashLightLineBlock(INIReader* reader)
{
    FlashLightSetInfo* const set = AppendRoomRecord(FlashLightSets);
    set->SetMode(FLASH_LIGHT_MODE_LINE);
    set->ReadFlashLightKeys(*reader, true);
}

// Direction into +0x30, the D3DLIGHT8 into +0x3c, Type into +0xa4. Id is never read.
// Retail: 0x06275960
void RoomData::AddSetScriptLight(unsigned long id, Csys const& frame,
                                    ThornLightProperties const* props, unsigned char type)
{
    (void)id;
    RoomLightInfo* const light = AppendRoomRecord(Lights);
    light->Frame = frame;
    light->Direction = props->Direction;
    light->D3d = props->D3d;
    light->Type = type;
}

// Retail: 0x062759b0
void RoomData::AddSetScriptProp(char const* templateObject, char const* name, int category,
                                   Csys const& frame, bool visible, bool lit, bool fog,
                                   bool roomMain, unsigned char lightGroup, signed char layer,
                                   unsigned long renderType, char const* loadout,
                                   unsigned long priorityID, bool runningLights)
{
    RoomPropInfo* const prop = AppendRoomRecord(Props);
    MallocStrcpy(const_cast<char**>(&prop->TemplateName), templateObject);
    MallocStrcpy(const_cast<char**>(&prop->Name), name);
    prop->Category = category;
    prop->Frame = frame;
    prop->Visible = visible;
    prop->Lit = lit;
    prop->Fog = fog;
    prop->RoomMain = roomMain;
    prop->LightGroup = lightGroup;
    prop->Layer = (unsigned char)layer;
    prop->RenderType = renderType;
    MallocStrcpy(const_cast<char**>(&prop->Loadout), loadout);
    prop->PriorityID = priorityID;
    prop->RunningLights = runningLights;
}

// No null test on the properties.
// Retail: 0x06275a50
void RoomData::AddSetScriptCamera(unsigned long id, Csys const& frame, char const* name,
                                     ThornCameraProperties const* camProps)
{
    (void)id;
    RoomCameraInfo* const info = AppendRoomRecord(Cameras);
    MallocStrcpy(const_cast<char**>(&info->Name), name);
    info->Frame = frame;
    info->Fov = camProps->Fovh;
    info->NearPlane = camProps->NearPlane;
    info->FarPlane = camProps->FarPlane;
}

// The id and the entity are not read.
// Retail: 0x06276180
void RoomData::AddSetScriptSetpoint(unsigned long id, Csys const& frame, char const* name,
                                       ThornEntity const* entity)
{
    (void)id;
    (void)entity;
    SetpointInfo* const setpoint = AppendRoomRecord(Setpoints);
    MallocStrcpy(const_cast<char**>(&setpoint->Name), name);
    setpoint->Frame = frame;
    setpoint->Props.ExtractFromName(name);
}

// Retail: 0x06275f30
void RoomData::UnsetupCamera()
{
    Camera.Destroy();
}

// The LAST match wins.
// Retail: 0x06275fa0
RoomCameraInfo const* RoomData::FindCamera(char const* name, char const* scriptName) const
{
    RoomCameraInfo const* found = nullptr;
    size_t index = 0;
    for (index = 0; index < Cameras.size(); ++index)
    {
        if (CallDacomStricmp(name, Cameras[index]->Name) == 0)
            found = Cameras[index];
    }
    if (found == nullptr)
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: script %s calls for camera %s which does not exist in room "
              ".ini = %s\n",
              g_RoomDataSource, 0x557, scriptName, name, FilePath);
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
    for (index = 0; index < Cameras.size(); ++index)
    {
        char candidate[0x400];
        MakeSetpointNameGeneric(Cameras[index]->Name, candidate);
        if (CallDacomStricmp(generic, candidate) == 0)
            found = Cameras[index];
    }
    if (found == nullptr)
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: script %s calls for a camera name matching */%s/*, but none "
              "exist in room .ini = %s\n",
              g_RoomDataSource, 0x578, scriptName, generic, FilePath);
    return found;
}

// The LAST match wins.
// Retail: 0x062761c0
SetpointInfo const* RoomData::FindSetpoint(char const* name, char const* scriptName) const
{
    SetpointInfo const* found = nullptr;
    size_t index = 0;
    for (index = 0; index < Setpoints.size(); ++index)
    {
        if (CallDacomStricmp(name, Setpoints[index]->Name) == 0)
            found = Setpoints[index];
    }
    if (found == nullptr)
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: script %s calls for setpoint %s which does not exist in room "
              ".ini = %s\n",
              g_RoomDataSource, 0x5a8, scriptName, name, FilePath);
    return found;
}

// As find_camera_generic, but the miss error names the pattern as given, not its
// reduction.
// Retail: 0x06276250
SetpointInfo const* RoomData::FindSetpointGeneric(char const* pattern, char const* scriptName) const
{
    char generic[0x400];
    MakeSetpointNameGeneric(pattern, generic);

    SetpointInfo const* found = nullptr;
    size_t index = 0;
    for (index = 0; index < Setpoints.size(); ++index)
    {
        char candidate[0x400];
        MakeSetpointNameGeneric(Setpoints[index]->Name, candidate);
        if (CallDacomStricmp(generic, candidate) == 0)
            found = Setpoints[index];
    }
    if (found == nullptr)
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: script %s calls for setpoint %s which does not exist in room "
              ".ini = %s\n",
              g_RoomDataSource, 0x5c8, scriptName, pattern, FilePath);
    return found;
}

// The LAST match wins, no message.
// Retail: 0x062763b0
CharPlaceInfo* RoomData::FindCharacterPlacement(char const* name)
{
    CharPlaceInfo* found = nullptr;
    size_t index = 0;
    for (index = 0; index < CharacterPlacements.size(); ++index)
    {
        if (CallDacomStricmp(name, CharacterPlacements[index]->Name) == 0)
            found = CharacterPlacements[index];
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
        MallocStrcpy(outName, setpoint->Name);
    *outFrame = setpoint->Frame;
    return setpoint;
}

// The part between the first and the last '/' (unbounded strcpy); fewer than two
// slashes yield "".
// Retail: 0x062764e0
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
